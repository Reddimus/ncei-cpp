// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/cdo/station.hpp"

#include "ncei/models/common.hpp"

#include "../pagination_detail.hpp"

template <>
struct glz::meta<ncei::CDOStation> {
	using T = ncei::CDOStation;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::id, "name", &T::name, "datacoverage", &T::data_coverage, "mindate",
			   &T::min_date, "maxdate", &T::max_date, "latitude", &T::latitude, "longitude",
			   &T::longitude, "elevation", &T::elevation, "elevationUnit", &T::elevation_unit);
};

namespace ncei {

Result<void> deserialize_station(std::string_view body, CDOStation& out) {
	return detail::deserialize_glaze(body, out);
}

template <>
Result<void> deserialize_cdo_list(std::string_view body, CDOResponse<CDOStation>& out) {
	return detail::deserialize_cdo_list_impl(body, out);
}

} // namespace ncei
