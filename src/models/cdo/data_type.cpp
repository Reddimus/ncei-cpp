// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/cdo/data_type.hpp"

#include "ncei/models/common.hpp"

#include "../pagination_detail.hpp"

template <>
struct glz::meta<ncei::DataType> {
	using T = ncei::DataType;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::id, "name", &T::name, "datacoverage", &T::data_coverage, "mindate",
			   &T::min_date, "maxdate", &T::max_date);
};

namespace ncei {

Result<void> deserialize_data_type(std::string_view body, DataType& out) {
	return detail::deserialize_glaze(body, out);
}

template <>
Result<void> deserialize_cdo_list(std::string_view body, CDOResponse<DataType>& out) {
	return detail::deserialize_cdo_list_impl(body, out);
}

} // namespace ncei
