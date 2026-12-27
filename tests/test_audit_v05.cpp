#include "ncei/cdo_client.hpp"
#include "ncei/csv_parser.hpp"
#include "ncei/data_service_client.hpp"
#include "ncei/error.hpp"
#include "ncei/models/common.hpp"
#include "ncei/models/data_service/data_point.hpp"
#include "ncei/monitoring_client.hpp"
#include "ncei/retry.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <gtest/gtest.h>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ncei {
namespace {

using namespace std::chrono_literals;

#ifdef _WIN32
using AuditSocket = SOCKET;
using AuditAddrLen = int;
constexpr AuditSocket kInvalidAuditSocket = INVALID_SOCKET;
constexpr int kAuditShutdown = SD_BOTH;
void close_audit_socket(AuditSocket s) {
	(void)::closesocket(s);
}
void init_audit_sockets() {
	struct WinsockInit {
		WinsockInit() {
			WSADATA data{};
			if (::WSAStartup(MAKEWORD(2, 2), &data) != 0) {
				throw std::runtime_error("WSAStartup failed");
			}
		}
		~WinsockInit() { (void)::WSACleanup(); }
	};
	static const WinsockInit initialized;
}
#else
using AuditSocket = int;
using AuditAddrLen = socklen_t;
constexpr AuditSocket kInvalidAuditSocket = -1;
constexpr int kAuditShutdown = SHUT_RDWR;
void close_audit_socket(AuditSocket s) {
	(void)::close(s);
}
void init_audit_sockets() {}
#endif

using AuditIoResult = decltype(::recv(AuditSocket{}, nullptr, 0, 0));

std::string make_http_reply(int status, std::string_view body,
							std::string_view extra_headers = {}) {
	return "HTTP/1.1 " + std::to_string(status) +
		   " Status\r\nContent-Length: " + std::to_string(body.size()) +
		   "\r\nConnection: close\r\n" + std::string(extra_headers) + "\r\n" + std::string(body);
}

class QueuedLoopbackServer {
public:
	explicit QueuedLoopbackServer(std::vector<std::string> replies)
		: replies_(replies.begin(), replies.end()) {
		init_audit_sockets();
		listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		addr.sin_port = 0;
		AuditAddrLen len = sizeof(addr);
		if (listener_ == kInvalidAuditSocket ||
			::bind(listener_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
			::listen(listener_, 8) != 0 ||
			::getsockname(listener_, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
			if (listener_ != kInvalidAuditSocket) {
				close_audit_socket(listener_);
			}
			throw std::runtime_error("Could not start the HTTP loopback server");
		}
		port_ = ntohs(addr.sin_port);
		worker_ = std::thread([this] { serve(); });
	}

	~QueuedLoopbackServer() {
		stopping_ = true;
		if (listener_ != kInvalidAuditSocket) {
			::shutdown(listener_, kAuditShutdown);
			close_audit_socket(listener_);
		}
		if (worker_.joinable()) {
			worker_.join();
		}
	}

	QueuedLoopbackServer(const QueuedLoopbackServer&) = delete;
	QueuedLoopbackServer& operator=(const QueuedLoopbackServer&) = delete;

	[[nodiscard]] std::string base_url() const {
		return "http://127.0.0.1:" + std::to_string(port_);
	}

	[[nodiscard]] std::vector<std::string> targets() const {
		const std::scoped_lock lock(mutex_);
		return targets_;
	}

private:
	void serve() {
		while (!stopping_) {
			const AuditSocket conn = ::accept(listener_, nullptr, nullptr);
			if (conn == kInvalidAuditSocket) {
				return;
			}
			handle(conn);
			close_audit_socket(conn);
		}
	}

	void handle(AuditSocket conn) {
		std::string req;
		std::array<char, 4096> buf{};
		while (req.find("\r\n\r\n") == std::string::npos) {
			const AuditIoResult n = ::recv(conn, buf.data(), static_cast<int>(buf.size()), 0);
			if (n <= 0) {
				return;
			}
			req.append(buf.data(), static_cast<std::size_t>(n));
		}
		const std::size_t line_end = req.find("\r\n");
		const std::string line = req.substr(0, line_end);
		const std::size_t sp1 = line.find(' ');
		const std::size_t sp2 = line.rfind(' ');
		std::string target;
		if (sp1 != std::string::npos && sp2 != std::string::npos && sp2 > sp1) {
			target = line.substr(sp1 + 1, sp2 - sp1 - 1);
		}

		std::string reply;
		{
			const std::scoped_lock lock(mutex_);
			targets_.push_back(target);
			if (!replies_.empty()) {
				reply = replies_.front();
				if (replies_.size() > 1) {
					replies_.pop_front();
				}
			} else {
				reply = make_http_reply(500, "{}");
			}
		}
#ifdef SO_NOSIGPIPE
		const int no_sigpipe = 1;
		(void)::setsockopt(conn, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe));
#endif
#ifdef MSG_NOSIGNAL
		constexpr int kFlags = MSG_NOSIGNAL;
#else
		constexpr int kFlags = 0;
#endif
		std::size_t sent = 0;
		while (sent < reply.size()) {
			const int chunk = static_cast<int>(std::min(reply.size() - sent, std::size_t{65536}));
			const AuditIoResult written = ::send(conn, reply.data() + sent, chunk, kFlags);
			if (written <= 0) {
				return;
			}
			sent += static_cast<std::size_t>(written);
		}
	}

	std::deque<std::string> replies_;
	AuditSocket listener_{kInvalidAuditSocket};
	std::uint16_t port_{0};
	std::atomic<bool> stopping_{false};
	std::thread worker_;
	mutable std::mutex mutex_;
	std::vector<std::string> targets_;
};

// --- CSV edge cases ---

TEST(CsvAuditTest, StripsUtf8BomAndHandlesBareCrAndCrlf) {
	const DelimitedParser parser(DelimitedParser::Delimiter::Comma);
	const std::string csv = "\xEF\xBB\xBF"
							"DATE,STATION,NAME\r\n"
							"2024-01-01,USW1,\"Line1\r\nLine2\"\r"
							"2024-01-02,USW2,\"Quoted \"\"Name\"\"\"  ,extra\r\n";

	const std::vector<std::string> header = parser.parse_header(csv);
	ASSERT_EQ(header.size(), 3u);
	EXPECT_EQ(header[0], "DATE");

	const DataPointCollection dpc = parse_csv_data(csv);
	ASSERT_EQ(dpc.columns.size(), 3u);
	EXPECT_EQ(dpc.columns[0], "DATE");
	ASSERT_EQ(dpc.records.size(), 2u);
	EXPECT_EQ(dpc.records[0].date, "2024-01-01");
	EXPECT_EQ(dpc.records[0].name, "Line1\r\nLine2");
	EXPECT_EQ(dpc.records[1].name, "Quoted \"Name\"");
}

TEST(CsvAuditTest, HandlesTrailingSpaceAndStrayCharsAfterClosingQuote) {
	const DelimitedParser parser(DelimitedParser::Delimiter::Comma);
	EXPECT_EQ(parser.parse_line("\"a\" ,b"), (std::vector<std::string>{"a", "b"}));
	EXPECT_EQ(parser.parse_line("\"a\"  "), (std::vector<std::string>{"a"}));
	EXPECT_EQ(parser.parse_line("\"a\"x,b"), (std::vector<std::string>{"ax", "b"}));
	EXPECT_EQ(parser.parse_line("\"a\" ,"), (std::vector<std::string>{"a", ""}));
}

TEST(CsvAuditTest, MissingColumnsAndStrictCoordsInCsvAndJson) {
	const std::string csv = "\xEF\xBB\xBF"
							"DATE,STATION,LATITUDE,LONGITUDE,ELEVATION,TMAX\r\n"
							"2024-01-01,USW1,35.89junk,NaN,inf\r\n";
	const DataPointCollection from_csv = parse_csv_data(csv);
	ASSERT_EQ(from_csv.records.size(), 1u);
	EXPECT_DOUBLE_EQ(from_csv.records[0].latitude, 0.0);
	EXPECT_DOUBLE_EQ(from_csv.records[0].longitude, 0.0);
	EXPECT_DOUBLE_EQ(from_csv.records[0].elevation, 0.0);
	EXPECT_FALSE(from_csv.records[0].get("TMAX").has_value());

	const std::string json = R"([{"DATE":"2024-01-01","STATION":"USW1","LATITUDE":"35.8917",)"
							 R"("LONGITUDE":"-78.7833","ELEVATION":"124.4","TMAX":"120"},)"
							 R"({"DATE":"2024-01-02","STATION":"USW1","PRCP":0.5}])";
	DataPointCollection from_json;
	ASSERT_TRUE(deserialize_data_point_collection(json, from_json));
	ASSERT_EQ(from_json.records.size(), 2u);
	EXPECT_DOUBLE_EQ(from_json.records[0].latitude, 35.8917);
	EXPECT_DOUBLE_EQ(from_json.records[0].longitude, -78.7833);
	EXPECT_DOUBLE_EQ(from_json.records[0].elevation, 124.4);
	EXPECT_NE(std::find(from_json.columns.begin(), from_json.columns.end(), "PRCP"),
			  from_json.columns.end());
	EXPECT_EQ(from_json.records[1].get("PRCP"), "0.5");

	DataPointCollection bad;
	EXPECT_FALSE(deserialize_data_point_collection("[123]", bad).has_value());
}

// --- Retry-After & HTTP 429 quota clarity ---

TEST(RetryAfterAuditTest, ParsesDeltaSecondsAndHttpDates) {
	EXPECT_EQ(parse_retry_after("0"), std::chrono::seconds(0));
	EXPECT_EQ(parse_retry_after(" 42 "), std::chrono::seconds(42));
	EXPECT_FALSE(parse_retry_after("-5").has_value());
	EXPECT_FALSE(parse_retry_after("+5").has_value());
	EXPECT_FALSE(parse_retry_after("5abc").has_value());
	EXPECT_FALSE(parse_retry_after("").has_value());

	// Past IMF-fixdate clamps to 0s
	EXPECT_EQ(parse_retry_after("Wed, 21 Oct 2015 07:28:00 GMT"), std::chrono::seconds(0));
	// Future IMF-fixdate returns positive duration
	const std::optional<std::chrono::seconds> future =
		parse_retry_after("Fri, 01 Jan 2099 00:00:00 GMT");
	ASSERT_TRUE(future.has_value());
	EXPECT_GT(future->count(), 0);
	EXPECT_FALSE(parse_retry_after("Fri, 31 Feb 2099 00:00:00 GMT").has_value());
	EXPECT_FALSE(parse_retry_after("???, 01 Jan 2099 00:00:00 GMT").has_value());
}

TEST(RetryAfterAuditTest, ResponseDelayHonorsHeaderCappedByMaxDelay) {
	RetryPolicy policy;
	policy.initial_delay = 200ms;
	policy.max_delay = 5000ms;
	policy.jitter_factor = 0.0;

	const HttpResponse with_small{429, "rate limited", {{"retry-after", "2"}}};
	EXPECT_EQ(calculate_retry_delay(1, policy, with_small), 2000ms);

	const HttpResponse with_huge{429, "rate limited", {{"Retry-After", "86400"}}};
	EXPECT_EQ(calculate_retry_delay(1, policy, with_huge), 5000ms);

	RetryPolicy subsec_zero;
	subsec_zero.initial_delay = 250ms;
	subsec_zero.max_delay = 500ms;
	subsec_zero.jitter_factor = 0.0;
	EXPECT_EQ(calculate_retry_delay(1, subsec_zero, HttpResponse{429, "", {{"Retry-After", "0"}}}),
			  0ms);
	EXPECT_EQ(calculate_retry_delay(
				  1, subsec_zero,
				  HttpResponse{429, "", {{"Retry-After", "Wed, 21 Oct 2015 07:28:00 GMT"}}}),
			  0ms);

	RetryPolicy subsec_one = subsec_zero;
	subsec_one.max_delay = 1500ms;
	EXPECT_EQ(calculate_retry_delay(1, subsec_one, HttpResponse{429, "", {{"Retry-After", "1"}}}),
			  1000ms);

	policy.respect_retry_after = false;
	EXPECT_EQ(calculate_retry_delay(1, policy, with_small), 200ms);
}

TEST(RetryAfterAuditTest, DistinguishesDailyQuotaFromBurstRateLimit) {
	const HttpResponse daily_429{
		429,
		R"({"status":"429","message":"Daily request quota exceeded"})",
		{{"Retry-After", "3600"}, {"X-Request-Id", "req-99"}},
	};
	RetryPolicy policy;
	EXPECT_FALSE(should_retry(daily_429, policy));

	const Error quota_err = Error::from_response(daily_429);
	EXPECT_EQ(quota_err.code, ErrorCode::QuotaExceeded);
	EXPECT_EQ(quota_err.correlation_id, "req-99");
	EXPECT_EQ(quota_err.retry_after, std::chrono::seconds(3600));
	EXPECT_NE(quota_err.detail.find("00:00 UTC"), std::string::npos);
	EXPECT_NE(quota_err.detail.find("Retry-After: 3600s"), std::string::npos);

	const HttpResponse burst_429{
		429,
		R"({"status":"429","message":"Too many requests per second"})",
		{{"Retry-After", "1"}},
	};
	EXPECT_TRUE(should_retry(burst_429, policy));
	const Error burst_err = Error::from_response(burst_429);
	EXPECT_EQ(burst_err.code, ErrorCode::RateLimited);
	EXPECT_EQ(burst_err.retry_after, std::chrono::seconds(1));

	// Object-shaped errors in Data Service response
	const Error ds_err = Error::from_response(
		400, R"({"errorMessage":"Bad Request","errors":[{"details":"invalid startDate"}]})");
	EXPECT_EQ(ds_err.code, ErrorCode::InvalidRequest);
	EXPECT_EQ(ds_err.detail, "invalid startDate");
}

// --- CDOClient bounds & pagination audit ---

TEST(CdoAuditTest, RejectsInvalidLimitOffsetAndEmptyIdsWithoutSpendingQuota) {
	QueuedLoopbackServer server({make_http_reply(404, "{}")});
	CDOClient::Config cfg;
	cfg.token = "tok";
	cfg.http.base_url = server.base_url();
	cfg.rate_limit.daily_limit = 50;
	CDOClient client(std::move(cfg));

	CDOListParams bad_low;
	bad_low.limit = 0;
	EXPECT_EQ(client.get_datasets(bad_low).error().code, ErrorCode::InvalidRequest);

	CDOListParams bad_high;
	bad_high.limit = 1001;
	EXPECT_EQ(client.get_stations(bad_high).error().code, ErrorCode::InvalidRequest);

	CDOListParams bad_offset;
	bad_offset.offset = 0;
	EXPECT_EQ(client.get_locations(bad_offset).error().code, ErrorCode::InvalidRequest);

	EXPECT_EQ(client.get_dataset("").error().code, ErrorCode::InvalidRequest);

	GetDataParams empty_ds;
	empty_ds.start_date = "2024-01-01";
	empty_ds.end_date = "2024-01-02";
	EXPECT_EQ(client.get_data(empty_ds).error().code, ErrorCode::InvalidRequest);
	EXPECT_EQ(client.get_data_all(empty_ds).error().code, ErrorCode::InvalidRequest);

	EXPECT_EQ(client.daily_requests_remaining(), 50);
	EXPECT_TRUE(server.targets().empty());
}

TEST(CdoAuditTest, MultiPageGetDataAllAndNonProgressGuard) {
	const std::string page1 =
		R"({"metadata":{"resultset":{"offset":1,"count":3,"limit":2}},)"
		R"("results":[{"date":"2024-01-01","datatype":"TMAX","station":"S1","value":10},)"
		R"({"date":"2024-01-02","datatype":"TMAX","station":"S1","value":12}]})";
	const std::string page2 =
		R"({"metadata":{"resultset":{"offset":3,"count":3,"limit":2}},)"
		R"("results":[{"date":"2024-01-03","datatype":"TMAX","station":"S1","value":14}]})";
	QueuedLoopbackServer server({make_http_reply(200, page1), make_http_reply(200, page2)});

	CDOClient::Config cfg;
	cfg.token = "tok";
	cfg.http.base_url = server.base_url();
	cfg.rate_limit.daily_limit = 100;
	CDOClient client(std::move(cfg));

	GetDataParams params;
	params.dataset_id = "GHCND";
	params.start_date = "2024-01-01";
	params.end_date = "2024-01-03";
	params.limit = 2;

	const Result<std::vector<DataRecord>> all = client.get_data_all(params);
	ASSERT_TRUE(all.has_value()) << all.error().message;
	ASSERT_EQ(all->size(), 3u);
	EXPECT_DOUBLE_EQ((*all)[2].value, 14.0);
	EXPECT_EQ(client.daily_requests_remaining(), 98);
	const std::vector<std::string> targets = server.targets();
	ASSERT_EQ(targets.size(), 2u);
	EXPECT_NE(targets[0].find("offset=1"), std::string::npos);
	EXPECT_NE(targets[1].find("offset=3"), std::string::npos);

	const std::string stalled_page =
		R"({"metadata":{"resultset":{"offset":1,"count":10,"limit":2}},)"
		R"("results":[{"date":"2024-01-01","datatype":"TMAX","station":"S1","value":10}]})";
	QueuedLoopbackServer stalled_server(
		{make_http_reply(200, page1), make_http_reply(200, stalled_page)});
	CDOClient::Config stalled_cfg;
	stalled_cfg.token = "tok";
	stalled_cfg.http.base_url = stalled_server.base_url();
	CDOClient stalled_client(std::move(stalled_cfg));
	const Result<std::vector<DataRecord>> stalled_res = stalled_client.get_data_all(params);
	ASSERT_FALSE(stalled_res.has_value());
	EXPECT_EQ(stalled_res.error().code, ErrorCode::ParseError);
}

// --- DataServiceClient & MonitoringClient loopback audit ---

TEST(DataServiceAuditTest, KeepsCsvSeparatorsUnencodedAndSupportsSearch) {
	const std::string search_body =
		R"({"results":[{"station":"USW00013874","station_name":"RDU, NC US",)"
		R"("lat":35.8917,"lon":-78.7833,"elevation":124.4,"datacoverage":1.0}]})";
	const std::string raw_pdf = "%PDF-1.7\n";
	QueuedLoopbackServer server({make_http_reply(200, search_body), make_http_reply(200, raw_pdf)});

	DataServiceClient::Config cfg;
	cfg.http.base_url = server.base_url();
	DataServiceClient client(std::move(cfg));

	// PDF rejected before touching network
	DataRequestParams pdf_params;
	pdf_params.dataset = "daily-summaries";
	pdf_params.format = ResponseFormat::PDF;
	EXPECT_EQ(client.get_data(pdf_params).error().code, ErrorCode::InvalidRequest);
	EXPECT_TRUE(server.targets().empty());

	// Search query preserves literal commas in stations/dataTypes/bbox while encoding opaque chars
	DataSearchParams search;
	search.dataset = "daily-summaries";
	search.stations = std::vector<std::string>{"USW1", "A&B"};
	search.data_types = std::vector<std::string>{"TMAX", "TMIN"};
	search.bbox = "40.0,-80.0,35.0,-75.0";
	search.text = "Raleigh NC";

	const Result<std::vector<DataSearchResult>> found = client.search_data(search);
	ASSERT_TRUE(found.has_value()) << found.error().message;
	ASSERT_EQ(found->size(), 1u);
	EXPECT_EQ((*found)[0].station_id, "USW00013874");
	EXPECT_DOUBLE_EQ((*found)[0].latitude, 35.8917);

	// Raw PDF succeeds via get_data_raw
	pdf_params.bbox = "40.0,-80.0,35.0,-75.0";
	const Result<std::string> raw = client.get_data_raw(pdf_params);
	ASSERT_TRUE(raw.has_value()) << raw.error().message;
	EXPECT_EQ(*raw, raw_pdf);

	const std::vector<std::string> targets = server.targets();
	ASSERT_EQ(targets.size(), 2u);
	EXPECT_NE(targets[0].find("stations=USW1,A%26B"), std::string::npos);
	EXPECT_NE(targets[0].find("dataTypes=TMAX,TMIN"), std::string::npos);
	EXPECT_NE(targets[0].find("bbox=40.0,-80.0,35.0,-75.0"), std::string::npos);
	EXPECT_NE(targets[0].find("text=Raleigh%20NC"), std::string::npos);
	EXPECT_NE(targets[1].find("boundingBox=40.0,-80.0,35.0,-75.0"), std::string::npos);
}

TEST(MonitoringAuditTest, LoopbackEndToEndFeeds) {
	const std::string cag_json =
		R"({"description":{"title":"Global","units":"C","base_period":"1901-2000"},)"
		R"("data":{"2024":{"departure":1.29}}})";
	const std::string gistemp_csv = "\xEF\xBB\xBF"
									"Banner\r\nYear,Jan,J-D\r\n2024,1.25,1.28\r\n";
	const std::string nsidc_csv =
		"year, mo, data-type, region, extent, area\r\n2024, 9, NRTSI-G, N, 4.28, 3.1\r\n";

	QueuedLoopbackServer server({
		make_http_reply(200, cag_json),
		make_http_reply(200, gistemp_csv),
		make_http_reply(200, nsidc_csv),
	});

	MonitoringClient::Config cfg;
	cfg.http.base_url = server.base_url();
	MonitoringClient client(std::move(cfg));

	const Result<CagSeries> cag = client.get_cag_global_annual(2024, 2024);
	ASSERT_TRUE(cag.has_value()) << cag.error().message;
	ASSERT_EQ(cag->data.size(), 1u);
	EXPECT_DOUBLE_EQ(cag->data[0].value, 1.29);

	const Result<GistempSeries> gistemp = client.get_gistemp_global();
	ASSERT_TRUE(gistemp.has_value()) << gistemp.error().message;
	ASSERT_EQ(gistemp->annual.size(), 1u);
	EXPECT_DOUBLE_EQ(gistemp->annual[0].value, 1.28);

	const Result<SeaIceSeries> ice = client.get_nsidc_arctic_extent(true, 9);
	ASSERT_TRUE(ice.has_value()) << ice.error().message;
	ASSERT_EQ(ice->extent.size(), 1u);
	EXPECT_EQ(ice->extent[0].period, "2024-09");
	EXPECT_DOUBLE_EQ(ice->extent[0].value, 4.28);
}

// --- v0.5.1 audit regressions ---

TEST(DataServiceAuditTest, ParsesLiveNestedSearchResultsAndGeoJsonCoordinates) {
	const std::string live_body = R"({
		"count": 2,
		"results": [
			{
				"id": "daily-summaries-latest.tar.gz:USW00013874.csv",
				"name": "USW00013874.csv",
				"startDate": "1930-01-01T00:00:00",
				"endDate": "2026-12-15T23:59:59",
				"centroid": [-84.44224, 33.62972],
				"location": {"type": "point", "coordinates": [-84.44224, 33.62972]},
				"stations": [
					{"id": "USW00013874",
					 "name": "ATLANTA HARTSFIELD JACKSON INTERNATIONAL AIRPORT, GA US"}
				]
			},
			{
				"id": "fallback-id",
				"name": "fallback-name",
				"startDate": "2000-01-01",
				"endDate": "2024-12-31",
				"location": {"type": "polygon", "coordinates": [[[-85.0, 33.0], [-84.0, 34.0]]]}
			}
		]
	})";

	std::vector<DataSearchResult> results;
	const Result<void> ok = deserialize_data_search_results(live_body, results);
	ASSERT_TRUE(ok.has_value()) << ok.error().message;
	ASSERT_EQ(results.size(), 2u);

	EXPECT_EQ(results[0].station_id, "USW00013874");
	EXPECT_EQ(results[0].station_name, "ATLANTA HARTSFIELD JACKSON INTERNATIONAL AIRPORT, GA US");
	EXPECT_DOUBLE_EQ(results[0].latitude, 33.62972);
	EXPECT_DOUBLE_EQ(results[0].longitude, -84.44224);
	EXPECT_EQ(results[0].min_date, "1930-01-01T00:00:00");
	EXPECT_EQ(results[0].max_date, "2026-12-15T23:59:59");

	EXPECT_EQ(results[1].station_id, "fallback-id");
	EXPECT_EQ(results[1].station_name, "fallback-name");
	EXPECT_DOUBLE_EQ(results[1].latitude, 0.0);
	EXPECT_DOUBLE_EQ(results[1].longitude, 0.0);
	EXPECT_EQ(results[1].min_date, "2000-01-01");
	EXPECT_EQ(results[1].max_date, "2024-12-31");

	// Malformed results preserves existing output on failure.
	EXPECT_FALSE(deserialize_data_search_results(R"({"results":123})", results).has_value());
	EXPECT_EQ(results.size(), 2u);

	// Valid numeric-string scalars and nulls still succeed.
	DataSearchResult numeric_str{};
	ASSERT_TRUE(deserialize_data_search_result(
		R"({"id":"ABC","latitude":"35.89","longitude":null,"elevation":"124.4"})", numeric_str));
	EXPECT_EQ(numeric_str.station_id, "ABC");
	EXPECT_DOUBLE_EQ(numeric_str.latitude, 35.89);
	EXPECT_DOUBLE_EQ(numeric_str.longitude, 0.0);
	EXPECT_DOUBLE_EQ(numeric_str.elevation, 124.4);

	// Flat fields win, then the centroid, then the station and point fallbacks.
	ASSERT_TRUE(deserialize_data_search_result(
		R"({"latitude":1,"centroid":[2,3],"location":{"type":"Point","coordinates":[4,5]},)"
		R"("elevation":0,"stations":[{"elevation":7}]})",
		numeric_str));
	EXPECT_DOUBLE_EQ(numeric_str.latitude, 1);
	EXPECT_DOUBLE_EQ(numeric_str.longitude, 2);
	EXPECT_DOUBLE_EQ(numeric_str.elevation, 0);
	ASSERT_TRUE(deserialize_data_search_result(
		R"({"location":{"type":"Point","coordinates":[4,5]},"stations":[{"elevation":"7"}]})",
		numeric_str));
	EXPECT_DOUBLE_EQ(numeric_str.longitude, 4);
	EXPECT_DOUBLE_EQ(numeric_str.latitude, 5);
	EXPECT_DOUBLE_EQ(numeric_str.elevation, 7);
}

TEST(DataServiceAuditTest, RejectsMalformedRecognizedScalarTypesInSearchResults) {
	DataSearchResult sentinel;
	sentinel.station_id = "KEEP";
	sentinel.station_name = "PRESERVED";
	sentinel.latitude = 12.34;
	sentinel.longitude = -56.78;

	const char* malformed_items[] = {
		R"({"id":"ABC","latitude":{},"longitude":-84.44})",
		R"({"id":"ABC","latitude":"not-a-number","longitude":-84.44})",
		R"({"id":"ABC","latitude":true,"longitude":-84.44})",
		R"({"id":{},"name":"X"})",
		R"({"id":"ABC","name":[]})",
		R"({"id":"ABC","mindate":123})",
		R"({"id":"ABC","startDate":{}})",
		R"({"id":"ABC","elevation":{}})",
		R"({"id":"ABC","datacoverage":"bad"})",
		R"({"stations":[{"id":{},"name":"X"}]})",
		R"({"stations":"not-an-array"})",
		R"({"location":{"type":"point","coordinates":[-84.44,{}]}})",
		R"({"centroid":[1,2],"location":{"type":"Point","coordinates":[3]}})",
		R"({"latitude":1,"longitude":2,"centroid":[false,3]})",
		R"({"elevation":0,"stations":[{"elevation":{}}]})",
	};

	for (const char* item : malformed_items) {
		DataSearchResult single = sentinel;
		const Result<void> single_res = deserialize_data_search_result(item, single);
		ASSERT_FALSE(single_res.has_value()) << item;
		EXPECT_EQ(single_res.error().code, ErrorCode::ParseError) << item;
		EXPECT_EQ(single.station_id, "KEEP") << item;
		EXPECT_DOUBLE_EQ(single.latitude, 12.34) << item;

		std::vector<DataSearchResult> envelope_out{sentinel};
		const std::string env_json = std::string(R"({"results":[)") + item + "]}";
		const Result<void> env_res = deserialize_data_search_results(env_json, envelope_out);
		ASSERT_FALSE(env_res.has_value()) << env_json;
		EXPECT_EQ(env_res.error().code, ErrorCode::ParseError) << env_json;
		ASSERT_EQ(envelope_out.size(), 1u) << env_json;
		EXPECT_EQ(envelope_out[0].station_id, "KEEP") << env_json;
		EXPECT_DOUBLE_EQ(envelope_out[0].latitude, 12.34) << env_json;
	}
}

TEST(DateRangeAuditTest, ExtremeAddDaysOffsetsDoNotOverflow) {
	EXPECT_THROW((void)add_days("2024-01-01", std::numeric_limits<std::int32_t>::max()),
				 std::out_of_range);
	EXPECT_THROW((void)add_days("1900-01-01", std::numeric_limits<std::int32_t>::min()),
				 std::out_of_range);
	EXPECT_THROW((void)add_days("9999-12-31", std::numeric_limits<std::int32_t>::max()),
				 std::out_of_range);
	EXPECT_THROW((void)add_days("0001-01-01", std::numeric_limits<std::int32_t>::min()),
				 std::out_of_range);
}

TEST(CsvAuditTest, MidFieldQuoteInUnquotedCellDoesNotMergeRows) {
	const DelimitedParser csv_parser(DelimitedParser::Delimiter::Comma);
	const std::vector<std::vector<std::string>> rows =
		csv_parser.parse("DATE,NOTE,VAL\n2024-01-01,5\" gauge,10\n2024-01-02,normal,20\n");
	ASSERT_EQ(rows.size(), 3u);
	EXPECT_EQ(rows[1], (std::vector<std::string>{"2024-01-01", "5\" gauge", "10"}));
	EXPECT_EQ(rows[2], (std::vector<std::string>{"2024-01-02", "normal", "20"}));

	const DelimitedParser ssv_parser(DelimitedParser::Delimiter::Space);
	const std::vector<std::vector<std::string>> ssv_rows =
		ssv_parser.parse("A B\n5\"x 1\n6\"y 2\n");
	ASSERT_EQ(ssv_rows.size(), 3u);
	EXPECT_EQ(ssv_rows[1], (std::vector<std::string>{"5\"x", "1"}));
	EXPECT_EQ(ssv_rows[2], (std::vector<std::string>{"6\"y", "2"}));
}

TEST(SecurityAuditTest, RejectsDotSegmentIdsAndMalformedHeadersOrUrls) {
	QueuedLoopbackServer server({make_http_reply(404, "{}")});
	CDOClient::Config cdo_cfg;
	cdo_cfg.token = "tok";
	cdo_cfg.http.base_url = server.base_url();
	cdo_cfg.rate_limit.daily_limit = 50;
	CDOClient cdo(std::move(cdo_cfg));

	EXPECT_EQ(cdo.get_dataset(".").error().code, ErrorCode::InvalidRequest);
	EXPECT_EQ(cdo.get_station("..").error().code, ErrorCode::InvalidRequest);
	EXPECT_EQ(cdo.daily_requests_remaining(), 50);

	DataServiceClient::Config ds_cfg;
	ds_cfg.http.base_url = server.base_url();
	DataServiceClient ds(std::move(ds_cfg));
	EXPECT_EQ(ds.get_dataset_metadata(".").error().code, ErrorCode::InvalidRequest);
	EXPECT_EQ(ds.get_dataset_metadata("..").error().code, ErrorCode::InvalidRequest);

	// Header name whitespace / semicolon / CTL rejection
	for (const char* bad_name : {"X-Bad;", "X-Bad Name", "X-Bad\tName", "X-Bad\x7f"}) {
		ClientConfig cfg;
		cfg.base_url = server.base_url();
		cfg.extra_headers = {{bad_name, "value"}};
		HttpClient http(std::move(cfg));
		const Result<HttpResponse> res = http.get("/ok");
		ASSERT_FALSE(res.has_value());
		EXPECT_EQ(res.error().code, ErrorCode::InvalidRequest);
	}

	// URL CR/LF control character rejection & non-HTTP protocol fails as InvalidRequest
	HttpClient http({.base_url = server.base_url()});
	EXPECT_EQ(http.get("/ok\r\nInjected: 1").error().code, ErrorCode::InvalidRequest);
	EXPECT_EQ(http.get("file:///etc/hosts").error().code, ErrorCode::InvalidRequest);
	EXPECT_TRUE(server.targets().empty());

	QueuedLoopbackServer redirect({make_http_reply(302, "", "Location: ftp://127.0.0.1/\r\n")});
	HttpClient redirected({.base_url = redirect.base_url()});
	const Result<HttpResponse> res = redirected.get("/redirect");
	ASSERT_FALSE(res);
	EXPECT_EQ(res.error().code, ErrorCode::NetworkError);

	// Disabling the body limit leaves the response header limit in force.
	std::string huge_headers;
	huge_headers.reserve(160 * 1024);
	const std::string hdr_line = "X-Pad: " + std::string(1000, 'a') + "\r\n";
	for (int i = 0; i < 150; ++i) {
		huge_headers += hdr_line;
	}
	for (const std::size_t limit : {ClientConfig{}.max_response_bytes, std::size_t{0}}) {
		QueuedLoopbackServer hdr_server({make_http_reply(200, "ok", huge_headers)});
		HttpClient bounded_http({.base_url = hdr_server.base_url(), .max_response_bytes = limit});
		const Result<HttpResponse> hdr_res = bounded_http.get("/huge-headers");
		ASSERT_FALSE(hdr_res.has_value());
		EXPECT_EQ(hdr_res.error().code, ErrorCode::InvalidRequest);
	}
}

} // namespace
} // namespace ncei
