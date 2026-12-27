#include "ncei/data_service_client.hpp"

#include "ncei/models/common.hpp"

#include <utility>

#include "../url.hpp"
#include "client_detail.hpp"

namespace ncei {

struct DataServiceClient::Impl {
	HttpClient http;
	RetryPolicy retry;

	Impl(ClientConfig http_config, RetryPolicy rp)
		: http(std::move(http_config)), retry(std::move(rp)) {}
};

DataServiceClient::DataServiceClient(Config config) {
	if (config.http.base_url.empty()) {
		config.http.base_url = "https://www.ncei.noaa.gov/access/services";
	}

	impl_ = std::make_unique<Impl>(std::move(config.http), config.retry);
}

DataServiceClient::~DataServiceClient() = default;
DataServiceClient::DataServiceClient(DataServiceClient&&) noexcept = default;
DataServiceClient& DataServiceClient::operator=(DataServiceClient&&) noexcept = default;

HttpClient& DataServiceClient::http_client() {
	return detail::require_http(impl_);
}

const HttpClient& DataServiceClient::http_client() const {
	return detail::require_http(impl_);
}

Result<HttpResponse> DataServiceClient::do_get(std::string_view path) {
	return detail::get_with_retry(impl_, path);
}

namespace {

template <typename Params>
void append_common_service_params(detail::QueryBuilder& query, const Params& params) {
	query.add_encoded("dataset", params.dataset);
	query.add_opt("startDate", params.start_date);
	query.add_opt("endDate", params.end_date);
	query.add_opt_csv("stations", params.stations);
	query.add_opt_csv("dataTypes", params.data_types);
}

} // namespace

std::string DataServiceClient::build_data_query(const DataRequestParams& params) {
	detail::QueryBuilder query("/data/v1");
	append_common_service_params(query, params);
	if (params.format) {
		query.add_raw("format", to_string(*params.format));
	}
	query.add_opt("units", params.units);
	query.add_opt_csv_string("boundingBox", params.bbox);
	query.add_opt_bool("includeAttributes", params.include_attributes);
	query.add_opt_bool("includeStationName", params.include_station_name);
	query.add_opt_bool("includeStationLocation", params.include_station_location);
	return std::move(query).finish();
}

std::string DataServiceClient::build_search_query(const DataSearchParams& params) {
	detail::QueryBuilder query("/search/v1/data");
	append_common_service_params(query, params);
	query.add_opt_csv_string("bbox", params.bbox);
	query.add_opt("text", params.text);
	return std::move(query).finish();
}

Result<DataPointCollection> DataServiceClient::get_data(const DataRequestParams& params) {
	if (params.dataset.empty()) {
		return std::unexpected(Error::invalid_request("Data Service dataset must not be empty"));
	}
	const ResponseFormat fmt = params.format.value_or(ResponseFormat::CSV);
	if (fmt == ResponseFormat::PDF || fmt == ResponseFormat::NetCDF) {
		return std::unexpected(
			Error::invalid_request("PDF/NetCDF formats cannot be parsed as DataPointCollection; "
								   "use get_data_raw() instead"));
	}

	Result<HttpResponse> response = detail::check_http_ok(do_get(build_data_query(params)));
	if (!response) {
		return std::unexpected(response.error());
	}

	switch (fmt) {
		case ResponseFormat::CSV:
			return parse_csv_data(response->body);
		case ResponseFormat::JSON: {
			DataPointCollection dpc;
			const Result<void> ec = deserialize_data_point_collection(response->body, dpc);
			if (!ec) {
				return std::unexpected(ec.error());
			}
			return dpc;
		}
		case ResponseFormat::SSV:
			return parse_ssv_data(response->body);
		case ResponseFormat::PDF:
		case ResponseFormat::NetCDF:
			break;
	}
	return std::unexpected(Error::invalid_request("Unknown response format"));
}

Result<std::string> DataServiceClient::get_data_raw(const DataRequestParams& params) {
	if (params.dataset.empty()) {
		return std::unexpected(Error::invalid_request("Data Service dataset must not be empty"));
	}
	Result<HttpResponse> response = detail::check_http_ok(do_get(build_data_query(params)));
	if (!response) {
		return std::unexpected(response.error());
	}
	return std::move(response->body);
}

Result<std::vector<DataSearchResult>>
DataServiceClient::search_data(const DataSearchParams& params) {
	if (params.dataset.empty()) {
		return std::unexpected(Error::invalid_request("Data Service dataset must not be empty"));
	}
	return detail::parse_http_body<std::vector<DataSearchResult>>(
		do_get(build_search_query(params)), deserialize_data_search_results);
}

Result<DatasetMetadata> DataServiceClient::get_dataset_metadata(const std::string& dataset_id) {
	if (dataset_id.empty() || dataset_id == "." || dataset_id == "..") {
		return std::unexpected(
			Error::invalid_request("Dataset ID must not be empty or a dot-segment"));
	}
	const std::string path = "/support/v3/datasets/" + detail::encode(dataset_id) + ".json";
	return detail::parse_http_body<DatasetMetadata>(do_get(path), deserialize_dataset_metadata);
}

} // namespace ncei
