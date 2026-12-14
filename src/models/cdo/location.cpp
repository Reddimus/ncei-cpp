// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/cdo/location.hpp"

#include "ncei/models/common.hpp"

#include "../pagination_detail.hpp"

template <>
struct glz::meta<ncei::Location> {
	using T = ncei::Location;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::id, "name", &T::name, "datacoverage", &T::data_coverage, "mindate",
			   &T::min_date, "maxdate", &T::max_date);
};

namespace ncei {

Result<void> deserialize_location(std::string_view body, Location& out) {
	return detail::deserialize_glaze(body, out);
}

template <>
Result<void> deserialize_cdo_list(std::string_view body, CDOResponse<Location>& out) {
	return detail::deserialize_cdo_list_impl(body, out);
}

} // namespace ncei
