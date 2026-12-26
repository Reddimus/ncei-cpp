#include "ncei/cdo_client.hpp"

#include "ncei/models/common.hpp"

#include <format>
#include <stdexcept>
#include <utility>

#include "../url.hpp"
#include "client_detail.hpp"

namespace ncei {

struct CDOClient::Impl {
	HttpClient http;
	RateLimiter rate_limiter;
	RetryPolicy retry;

	Impl(ClientConfig http_config, RateLimiter::Config rl_config, RetryPolicy rp)
		: http(std::move(http_config)), rate_limiter(rl_config), retry(std::move(rp)) {}
};

namespace {

Result<void> validate_pagination_bounds(const std::optional<std::int32_t>& limit,
										const std::optional<std::int32_t>& offset) {
	if (limit && (*limit < kCdoMinLimit || *limit > kCdoMaxLimit)) {
		return std::unexpected(Error::invalid_request(
			std::format("CDO limit must be between {} and {}", kCdoMinLimit, kCdoMaxLimit)));
	}
	if (offset && *offset < kCdoMinOffset) {
		return std::unexpected(
			Error::invalid_request(std::format("CDO offset must be >= {}", kCdoMinOffset)));
	}
	return {};
}

Error make_quota_error(const RateLimiter& limiter) {
	Error err = Error::quota_exceeded("CDO daily request quota exceeded");
	err.detail = std::format("Daily limit of {} requests reached; quota resets at 00:00 UTC",
							 limiter.config().daily_limit);
	return err;
}

template <typename T, typename Getter>
Result<CDOResponse<T>> fetch_cdo_list(Getter&& get_fn, const std::string& query,
									  const CDOListParams& params) {
	const Result<void> valid = validate_pagination_bounds(params.limit, params.offset);
	if (!valid) {
		return std::unexpected(valid.error());
	}
	return detail::parse_http_body<CDOResponse<T>>(
		get_fn(query),
		[](std::string_view body, CDOResponse<T>& out) { return deserialize_cdo_list(body, out); });
}

template <typename T, typename Getter, typename Deserializer>
Result<T> fetch_cdo_single(Getter&& get_fn, std::string_view base, const std::string& id,
						   Deserializer&& deserializer) {
	if (id.empty() || id == "." || id == "..") {
		return std::unexpected(
			Error::invalid_request("CDO resource ID must not be empty or a dot-segment"));
	}
	const std::string path = std::string(base) + "/" + detail::encode(id);
	return detail::parse_http_body<T>(get_fn(path), std::forward<Deserializer>(deserializer));
}

template <typename Params>
void append_common_cdo_params(detail::QueryBuilder& query, const Params& params) {
	query.add_opt("locationid", params.location_id);
	query.add_opt("stationid", params.station_id);
	query.add_opt("sortfield", params.sort_field);
	query.add_opt("sortorder", params.sort_order);
	query.add_opt_int("limit", params.limit);
	query.add_opt_int("offset", params.offset);
}

} // namespace

CDOClient::CDOClient(Config config) {
	if (config.http.base_url.empty()) {
		config.http.base_url = "https://www.ncei.noaa.gov/cdo-web/api/v2";
	}
	config.http.extra_headers.emplace_back("token", config.token);

	impl_ = std::make_unique<Impl>(std::move(config.http), config.rate_limit, config.retry);
}

CDOClient::~CDOClient() = default;
CDOClient::CDOClient(CDOClient&&) noexcept = default;
CDOClient& CDOClient::operator=(CDOClient&&) noexcept = default;

HttpClient& CDOClient::http_client() {
	return detail::require_http(impl_);
}

const HttpClient& CDOClient::http_client() const {
	return detail::require_http(impl_);
}

std::int32_t CDOClient::daily_requests_remaining() const noexcept {
	return impl_ ? impl_->rate_limiter.daily_requests_remaining() : 0;
}

Result<HttpResponse> CDOClient::do_get(std::string_view path) {
	if (!impl_) {
		return std::unexpected(Error::network("Client not initialized"));
	}
	return with_retry(
		[&] -> Result<HttpResponse> {
			if (impl_->rate_limiter.daily_requests_remaining() <= 0) {
				return std::unexpected(make_quota_error(impl_->rate_limiter));
			}
			if (!impl_->rate_limiter.acquire()) {
				if (impl_->rate_limiter.daily_requests_remaining() <= 0) {
					return std::unexpected(make_quota_error(impl_->rate_limiter));
				}
				return std::unexpected(
					Error::rate_limited("CDO per-second rate limiter timed out"));
			}
			return impl_->http.get(path);
		},
		impl_->retry);
}

std::string CDOClient::build_list_query(std::string_view base, const CDOListParams& params) {
	detail::QueryBuilder query(base);
	query.add_opt("datasetid", params.dataset_id);
	query.add_opt("datatypeid", params.data_type_id);
	query.add_opt("datacategoryid", params.data_category_id);
	query.add_opt("locationcategoryid", params.location_category_id);
	query.add_opt("startdate", params.start_date);
	query.add_opt("enddate", params.end_date);
	append_common_cdo_params(query, params);
	return std::move(query).finish();
}

std::string CDOClient::build_data_query(const GetDataParams& params) {
	detail::QueryBuilder query("/data");
	query.add_encoded("datasetid", params.dataset_id);
	query.add_encoded("startdate", params.start_date);
	query.add_encoded("enddate", params.end_date);
	if (params.data_type_ids) {
		for (const std::string& dt : *params.data_type_ids) {
			query.add_encoded("datatypeid", dt);
		}
	}
	append_common_cdo_params(query, params);
	query.add_opt("units", params.units);
	query.add_opt_bool("includemetadata", params.include_metadata);
	return std::move(query).finish();
}

Result<CDOResponse<Dataset>> CDOClient::get_datasets(const CDOListParams& params) {
	return fetch_cdo_list<Dataset>([this](std::string_view p) { return do_get(p); },
								   build_list_query("/datasets", params), params);
}

Result<Dataset> CDOClient::get_dataset(const std::string& id) {
	return fetch_cdo_single<Dataset>([this](std::string_view p) { return do_get(p); }, "/datasets",
									 id, deserialize_dataset);
}

Result<CDOResponse<DataCategory>> CDOClient::get_data_categories(const CDOListParams& params) {
	return fetch_cdo_list<DataCategory>([this](std::string_view p) { return do_get(p); },
										build_list_query("/datacategories", params), params);
}

Result<DataCategory> CDOClient::get_data_category(const std::string& id) {
	return fetch_cdo_single<DataCategory>([this](std::string_view p) { return do_get(p); },
										  "/datacategories", id, deserialize_data_category);
}

Result<CDOResponse<DataType>> CDOClient::get_data_types(const CDOListParams& params) {
	return fetch_cdo_list<DataType>([this](std::string_view p) { return do_get(p); },
									build_list_query("/datatypes", params), params);
}

Result<DataType> CDOClient::get_data_type(const std::string& id) {
	return fetch_cdo_single<DataType>([this](std::string_view p) { return do_get(p); },
									  "/datatypes", id, deserialize_data_type);
}

Result<CDOResponse<LocationCategory>>
CDOClient::get_location_categories(const CDOListParams& params) {
	return fetch_cdo_list<LocationCategory>([this](std::string_view p) { return do_get(p); },
											build_list_query("/locationcategories", params),
											params);
}

Result<LocationCategory> CDOClient::get_location_category(const std::string& id) {
	return fetch_cdo_single<LocationCategory>([this](std::string_view p) { return do_get(p); },
											  "/locationcategories", id,
											  deserialize_location_category);
}

Result<CDOResponse<Location>> CDOClient::get_locations(const CDOListParams& params) {
	return fetch_cdo_list<Location>([this](std::string_view p) { return do_get(p); },
									build_list_query("/locations", params), params);
}

Result<Location> CDOClient::get_location(const std::string& id) {
	return fetch_cdo_single<Location>([this](std::string_view p) { return do_get(p); },
									  "/locations", id, deserialize_location);
}

Result<CDOResponse<CDOStation>> CDOClient::get_stations(const CDOListParams& params) {
	return fetch_cdo_list<CDOStation>([this](std::string_view p) { return do_get(p); },
									  build_list_query("/stations", params), params);
}

Result<CDOStation> CDOClient::get_station(const std::string& id) {
	return fetch_cdo_single<CDOStation>([this](std::string_view p) { return do_get(p); },
										"/stations", id, deserialize_station);
}

Result<CDOResponse<DataRecord>> CDOClient::get_data(const GetDataParams& params) {
	if (params.dataset_id.empty() || params.start_date.empty() || params.end_date.empty()) {
		return std::unexpected(
			Error::invalid_request("CDO get_data requires dataset_id, start_date, and end_date"));
	}
	const Result<void> valid = validate_pagination_bounds(params.limit, params.offset);
	if (!valid) {
		return std::unexpected(valid.error());
	}
	return detail::parse_http_body<CDOResponse<DataRecord>>(
		do_get(build_data_query(params)), [](std::string_view body, CDOResponse<DataRecord>& out) {
			return deserialize_cdo_list(body, out);
		});
}

Result<std::vector<DataRecord>> CDOClient::get_data_all(const GetDataParams& params) {
	if (params.dataset_id.empty()) {
		return std::unexpected(Error::invalid_request("CDO dataset_id must not be empty"));
	}
	const Result<void> valid = validate_pagination_bounds(params.limit, params.offset);
	if (!valid) {
		return std::unexpected(valid.error());
	}

	std::vector<DateRange> ranges;
	try {
		ranges = split_date_range(params.start_date, params.end_date);
	} catch (const std::invalid_argument& error) {
		return std::unexpected(Error::invalid_request(error.what()));
	} catch (const std::out_of_range& error) {
		return std::unexpected(Error::invalid_request(error.what()));
	}

	std::vector<DataRecord> all_records;
	for (std::size_t idx = 0; idx < ranges.size(); ++idx) {
		const DateRange& range = ranges[idx];
		std::int32_t current_offset =
			idx == 0 ? params.offset.value_or(kCdoMinOffset) : kCdoMinOffset;
		bool has_more = true;

		while (has_more) {
			GetDataParams chunk_params = params;
			chunk_params.start_date = range.first;
			chunk_params.end_date = range.second;
			chunk_params.offset = current_offset;
			if (!chunk_params.limit) {
				chunk_params.limit = kCdoMaxLimit;
			}

			Result<CDOResponse<DataRecord>> result = get_data(chunk_params);
			if (!result) {
				return std::unexpected(result.error());
			}

			if (result->has_more() && result->next_offset() <= current_offset) {
				return std::unexpected(Error::parse("CDO pagination did not advance"));
			}
			for (DataRecord& record : result->results) {
				all_records.push_back(std::move(record));
			}

			has_more = result->has_more() && !result->results.empty() &&
					   result->next_offset() > current_offset;
			if (has_more) {
				current_offset = result->next_offset();
			}
		}
	}

	return all_records;
}

} // namespace ncei
