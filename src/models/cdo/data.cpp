// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/cdo/data.hpp"

#include "ncei/models/common.hpp"

#include "../pagination_detail.hpp"

template <>
struct glz::meta<ncei::DataRecord> {
	using T = ncei::DataRecord;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("date", &T::date, "datatype", &T::datatype, "station", &T::station, "attributes",
			   &T::attributes, "value", &T::value);
};

namespace ncei {

Result<void> deserialize_data_record(std::string_view body, DataRecord& out) {
	return detail::deserialize_glaze(body, out);
}

template <>
Result<void> deserialize_cdo_list(std::string_view body, CDOResponse<DataRecord>& out) {
	return detail::deserialize_cdo_list_impl(body, out);
}

} // namespace ncei
