// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/data_service/search_result.hpp"

#include "ncei/models/common.hpp"

#include "../../parse_detail.hpp"
#include "../common_glaze_detail.hpp"

namespace ncei::detail {

struct DataSearchEnvelope {
	std::vector<DataSearchResult> results;
};

} // namespace ncei::detail

template <>
struct glz::meta<ncei::DataSearchResult> {
	using T = ncei::DataSearchResult;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::station_id, "station", &T::station_id, "name", &T::station_name,
			   "station_name", &T::station_name, "latitude", &T::latitude, "lat", &T::latitude,
			   "longitude", &T::longitude, "lon", &T::longitude, "elevation", &T::elevation,
			   "mindate", &T::min_date, "maxdate", &T::max_date, "datacoverage", &T::data_coverage);
};

template <>
struct glz::meta<ncei::detail::DataSearchEnvelope> {
	using T = ncei::detail::DataSearchEnvelope;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("results", &T::results);
};

template <>
struct glz::meta<ncei::DatasetSearchResult> {
	using T = ncei::DatasetSearchResult;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("uid", &T::uid, "name", &T::name, "description", &T::description, "startDate",
			   &T::start_date, "endDate", &T::end_date, "dataTypes", &T::data_types);
};

namespace ncei {

Result<void> deserialize_data_search_result(std::string_view body, DataSearchResult& out) {
	return detail::deserialize_glaze(body, out);
}

Result<void> deserialize_data_search_results(std::string_view body,
											 std::vector<DataSearchResult>& out) {
	const std::string_view trimmed = detail::trim_view(body);
	if (trimmed.starts_with('[')) {
		return detail::deserialize_glaze(body, out);
	}
	detail::DataSearchEnvelope envelope{};
	Result<void> ec = detail::deserialize_glaze(body, envelope);
	if (!ec) {
		return ec;
	}
	out = std::move(envelope.results);
	return {};
}

Result<void> deserialize_dataset_search_result(std::string_view body, DatasetSearchResult& out) {
	return detail::deserialize_glaze(body, out);
}

} // namespace ncei
