// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/data_service/dataset_metadata.hpp"

#include "ncei/models/common.hpp"

#include "../common_glaze_detail.hpp"

template <>
struct glz::meta<ncei::DatasetField> {
	using T = ncei::DatasetField;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::id, "name", &T::name, "description", &T::description, "dataType",
			   &T::data_type, "units", &T::units, "scaleFactor", &T::scale_factor);
};

template <>
struct glz::meta<ncei::DatasetMetadata> {
	using T = ncei::DatasetMetadata;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("id", &T::id, "name", &T::name, "description", &T::description, "fields", &T::fields,
			   "dataTypes", &T::fields);
};

namespace ncei {

Result<void> deserialize_dataset_metadata(std::string_view body, DatasetMetadata& out) {
	return detail::deserialize_glaze(body, out);
}

} // namespace ncei
