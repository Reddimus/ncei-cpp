// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/monitoring_client.hpp"

#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "client_detail.hpp"

namespace ncei {

struct MonitoringClient::Impl {
	HttpClient http;
	RetryPolicy retry;

	Impl(ClientConfig http_config, RetryPolicy rp)
		: http(std::move(http_config)), retry(std::move(rp)) {}
};

namespace {

std::string resolve_feed_url(const HttpClient& http, std::string_view origin,
							 std::string_view path) {
	if (!http.config().base_url.empty()) {
		return std::string(path);
	}
	std::string url;
	url.reserve(origin.size() + path.size());
	url.append(origin);
	url.append(path);
	return url;
}

} // namespace

MonitoringClient::MonitoringClient(Config config) {
	impl_ = std::make_unique<Impl>(std::move(config.http), config.retry);
}

MonitoringClient::~MonitoringClient() = default;
MonitoringClient::MonitoringClient(MonitoringClient&&) noexcept = default;
MonitoringClient& MonitoringClient::operator=(MonitoringClient&&) noexcept = default;

HttpClient& MonitoringClient::http_client() {
	return detail::require_http(impl_);
}

const HttpClient& MonitoringClient::http_client() const {
	return detail::require_http(impl_);
}

Result<HttpResponse> MonitoringClient::fetch(const std::string& url) {
	return detail::check_http_ok(detail::get_with_retry(impl_, url));
}

Result<CagSeries> MonitoringClient::get_cag_global_annual(int start_year, int end_year) {
	if (start_year < 1 || end_year > 9999 || start_year > end_year) {
		return std::unexpected(Error::invalid_request("Invalid year range"));
	}
	if (!impl_) {
		return std::unexpected(Error::network("Client not initialized"));
	}
	const std::string path = std::format("/access/monitoring/climate-at-a-glance/global/"
										 "time-series/globe/land_ocean/12/1/{}-{}/data.json",
										 start_year, end_year);
	const std::string url = resolve_feed_url(impl_->http, "https://www.ncei.noaa.gov", path);
	return detail::parse_http_body<CagSeries>(detail::get_with_retry(impl_, url),
											  deserialize_cag_series);
}

Result<GistempSeries> MonitoringClient::get_gistemp_global() {
	if (!impl_) {
		return std::unexpected(Error::network("Client not initialized"));
	}
	const std::string url = resolve_feed_url(impl_->http, "https://data.giss.nasa.gov",
											 "/gistemp/tabledata_v4/GLB.Ts+dSST.csv");
	return detail::parse_http_body<GistempSeries>(detail::get_with_retry(impl_, url),
												  deserialize_gistemp_csv);
}

Result<SeaIceSeries> MonitoringClient::get_nsidc_arctic_extent(bool monthly, int month) {
	if (monthly && (month < 1 || month > 12)) {
		return std::unexpected(Error::invalid_request("Invalid month"));
	}
	if (!impl_) {
		return std::unexpected(Error::network("Client not initialized"));
	}
	const std::string path =
		monthly ? std::format("/NOAA/G02135/north/monthly/data/N_{:02d}_extent_v4.0.csv", month)
				: std::string("/NOAA/G02135/north/daily/data/N_seaice_extent_daily_v4.0.csv");
	const std::string url = resolve_feed_url(impl_->http, "https://noaadata.apps.nsidc.org", path);
	return detail::parse_http_body<SeaIceSeries>(
		detail::get_with_retry(impl_, url), [monthly](std::string_view body, SeaIceSeries& out) {
			return deserialize_nsidc_sea_ice_csv(body, monthly, out);
		});
}

} // namespace ncei
