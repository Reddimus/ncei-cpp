// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/cdo/location_category.hpp"

#include "ncei/models/common.hpp"

#include "../pagination_detail.hpp"

template <>
struct glz::meta<ncei::LocationCategory> {
	using T = ncei::LocationCategory;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::id, "name", &T::name);
};

namespace ncei {

Result<void> deserialize_location_category(std::string_view body, LocationCategory& out) {
	return detail::deserialize_glaze(body, out);
}

template <>
Result<void> deserialize_cdo_list(std::string_view body, CDOResponse<LocationCategory>& out) {
	return detail::deserialize_cdo_list_impl(body, out);
}

} // namespace ncei
