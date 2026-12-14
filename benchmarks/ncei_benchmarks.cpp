#include "ncei/csv_parser.hpp"
#include "ncei/models/cdo/data.hpp"
#include "ncei/models/cdo/station.hpp"
#include "ncei/models/common.hpp"
#include "ncei/models/data_service/data_point.hpp"
#include "ncei/pagination.hpp"

#include <benchmark/benchmark.h>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <string>
#include <vector>

#include "alloc_counter.hpp"

namespace {

std::string make_cdo_stations_payload(int count) {
	std::string json;
	json.reserve(static_cast<std::size_t>(count) * 240 + 128);
	std::back_insert_iterator<std::string> out(json);
	std::format_to(out,
				   R"({{"metadata":{{"resultset":{{"offset":1,"count":{},"limit":{}}}}},)"
				   R"("results":[)",
				   count, count);
	for (int i = 0; i < count; ++i) {
		if (i != 0) {
			json += ',';
		}
		std::format_to(
			out,
			R"({{"id":"GHCND:USW{:011d}","name":"STATION NAME {}","datacoverage":{:.2f},)"
			R"("mindate":"1948-01-01","maxdate":"2024-12-31","latitude":{:.4f},)"
			R"("longitude":{:.4f},"elevation":{:.1f},"elevationUnit":"METERS"}})",
			i, i, 0.9 + (i % 10) * 0.01, 25.0 + i * 0.1, -120.0 + i * 0.5, 10.0 + i * 1.5);
	}
	json += "]}";
	return json;
}

std::string make_cdo_data_payload(int count) {
	std::string json;
	json.reserve(static_cast<std::size_t>(count) * 140 + 128);
	std::back_insert_iterator<std::string> out(json);
	std::format_to(out,
				   R"({{"metadata":{{"resultset":{{"offset":1,"count":{},"limit":{}}}}},)"
				   R"("results":[)",
				   count, count);
	for (int i = 0; i < count; ++i) {
		if (i != 0) {
			json += ',';
		}
		std::format_to(out,
					   R"({{"date":"2024-01-{:02d}T00:00:00","datatype":"TMAX",)"
					   R"("station":"GHCND:USW00013874","attributes":",,N,2400","value":{:.1f}}})",
					   (i % 28) + 1, 10.0 + (i % 30) * 0.5);
	}
	json += "]}";
	return json;
}

std::string make_data_service_csv(int rows) {
	std::string csv = "DATE,STATION,NAME,LATITUDE,LONGITUDE,ELEVATION,TMAX,TMIN,PRCP\r\n";
	csv.reserve(static_cast<std::size_t>(rows) * 96 + 64);
	std::back_insert_iterator<std::string> out(csv);
	for (int i = 0; i < rows; ++i) {
		std::format_to(out,
					   "2024-01-{:02d},USW00013874,\"RALEIGH DURHAM, NC US\",35.8917,-78.7833,"
					   "124.4,{},{},{:.1f}\r\n",
					   (i % 28) + 1, 120 + (i % 40), 30 + (i % 25), (i % 10) * 0.2);
	}
	return csv;
}

std::string make_data_service_json(int rows) {
	std::string json = "[";
	json.reserve(static_cast<std::size_t>(rows) * 180 + 16);
	std::back_insert_iterator<std::string> out(json);
	for (int i = 0; i < rows; ++i) {
		if (i != 0) {
			json += ',';
		}
		std::format_to(out,
					   R"({{"DATE":"2024-01-{:02d}","STATION":"USW00013874",)"
					   R"("NAME":"RALEIGH DURHAM, NC US","LATITUDE":"35.8917",)"
					   R"("LONGITUDE":"-78.7833","ELEVATION":"124.4",)"
					   R"("TMAX":"{}","TMIN":"{}","PRCP":"{:.1f}"}})",
					   (i % 28) + 1, 120 + (i % 40), 30 + (i % 25), (i % 10) * 0.2);
	}
	json += ']';
	return json;
}

void record_alloc_counters(benchmark::State& state, ncei::bench::AllocSnapshot before,
						   ncei::bench::AllocSnapshot after, std::size_t payload_bytes) {
	const std::uint64_t iterations = static_cast<std::uint64_t>(state.iterations());
	state.SetBytesProcessed(static_cast<std::int64_t>(iterations * payload_bytes));
	const double denom = iterations > 0 ? static_cast<double>(iterations) : 1.0;
	state.counters["allocs/op"] =
		static_cast<double>(after.allocations - before.allocations) / denom;
	state.counters["bytes/op"] = static_cast<double>(after.bytes - before.bytes) / denom;
}

void BM_CdoStationsPaginatedJson(benchmark::State& state) {
	const std::string payload = make_cdo_stations_payload(100);
	const ncei::bench::AllocSnapshot before = ncei::bench::read_alloc_counters();
	for (benchmark::State::StateIterator::value_type _ : state) {
		(void)_;
		ncei::CDOResponse<ncei::CDOStation> out;
		ncei::Result<void> res = ncei::deserialize_cdo_list(payload, out);
		benchmark::DoNotOptimize(res);
		benchmark::DoNotOptimize(out);
	}
	const ncei::bench::AllocSnapshot after = ncei::bench::read_alloc_counters();
	record_alloc_counters(state, before, after, payload.size());
}

void BM_CdoDataRecordsPaginatedJson(benchmark::State& state) {
	const std::string payload = make_cdo_data_payload(500);
	const ncei::bench::AllocSnapshot before = ncei::bench::read_alloc_counters();
	for (benchmark::State::StateIterator::value_type _ : state) {
		(void)_;
		ncei::CDOResponse<ncei::DataRecord> out;
		ncei::Result<void> res = ncei::deserialize_cdo_list(payload, out);
		benchmark::DoNotOptimize(res);
		benchmark::DoNotOptimize(out);
	}
	const ncei::bench::AllocSnapshot after = ncei::bench::read_alloc_counters();
	record_alloc_counters(state, before, after, payload.size());
}

void BM_DataServiceCsvParse(benchmark::State& state) {
	const std::string payload = make_data_service_csv(500);
	const ncei::bench::AllocSnapshot before = ncei::bench::read_alloc_counters();
	for (benchmark::State::StateIterator::value_type _ : state) {
		(void)_;
		ncei::DataPointCollection out = ncei::parse_csv_data(payload);
		benchmark::DoNotOptimize(out);
	}
	const ncei::bench::AllocSnapshot after = ncei::bench::read_alloc_counters();
	record_alloc_counters(state, before, after, payload.size());
}

void BM_DataServiceJsonParse(benchmark::State& state) {
	const std::string payload = make_data_service_json(200);
	const ncei::bench::AllocSnapshot before = ncei::bench::read_alloc_counters();
	for (benchmark::State::StateIterator::value_type _ : state) {
		(void)_;
		ncei::DataPointCollection out;
		ncei::Result<void> res = ncei::deserialize_data_point_collection(payload, out);
		benchmark::DoNotOptimize(res);
		benchmark::DoNotOptimize(out);
	}
	const ncei::bench::AllocSnapshot after = ncei::bench::read_alloc_counters();
	record_alloc_counters(state, before, after, payload.size());
}

void BM_DelimitedParserQuotedMultiline(benchmark::State& state) {
	std::string payload = "\xEF\xBB\xBF"
						  "ID,NOTE,VAL\r\n";
	for (int i = 0; i < 250; ++i) {
		payload += "USW00013874,\"Station \"\"RDU\"\"\r\nNorth Carolina\",124.4\r\n";
	}
	const ncei::DelimitedParser parser(ncei::DelimitedParser::Delimiter::Comma);
	const ncei::bench::AllocSnapshot before = ncei::bench::read_alloc_counters();
	for (benchmark::State::StateIterator::value_type _ : state) {
		(void)_;
		std::vector<std::vector<std::string>> rows = parser.parse(payload);
		benchmark::DoNotOptimize(rows);
	}
	const ncei::bench::AllocSnapshot after = ncei::bench::read_alloc_counters();
	record_alloc_counters(state, before, after, payload.size());
}

BENCHMARK(BM_CdoStationsPaginatedJson);
BENCHMARK(BM_CdoDataRecordsPaginatedJson);
BENCHMARK(BM_DataServiceCsvParse);
BENCHMARK(BM_DataServiceJsonParse);
BENCHMARK(BM_DelimitedParserQuotedMultiline);

} // namespace
