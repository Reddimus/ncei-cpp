// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/cdo/data_category.hpp"

#include "ncei/models/common.hpp"

#include "../pagination_detail.hpp"

template <>
struct glz::meta<ncei::DataCategory> {
	using T = ncei::DataCategory;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::id, "name", &T::name);
};

namespace ncei {

Result<void> deserialize_data_category(std::string_view body, DataCategory& out) {
	return detail::deserialize_glaze(body, out);
}

template <>
Result<void> deserialize_cdo_list(std::string_view body, CDOResponse<DataCategory>& out) {
	return detail::deserialize_cdo_list_impl(body, out);
}

} // namespace ncei
