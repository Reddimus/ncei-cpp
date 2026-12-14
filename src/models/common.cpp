// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/common.hpp"

#include <cmath>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <string>

#include "../parse_detail.hpp"
#include "common_glaze_detail.hpp"

namespace ncei::detail {

std::string get_string(const glz::generic& obj, const char* key) {
	if (!obj.is_object()) {
		return {};
	}
	const glz::generic::object_t& o = obj.get_object();
	const glz::generic::object_t::const_iterator it = o.find(key);
	if (it == o.end() || !it->second.is_string()) {
		return {};
	}
	return it->second.get<std::string>();
}

double get_double(const glz::generic& obj, const char* key, double def) {
	if (!obj.is_object()) {
		return def;
	}
	const glz::generic::object_t& o = obj.get_object();
	const glz::generic::object_t::const_iterator it = o.find(key);
	if (it == o.end()) {
		return def;
	}
	if (it->second.is_number()) {
		const double value = it->second.get<double>();
		return std::isfinite(value) ? value : def;
	}
	if (it->second.is_string()) {
		double value = def;
		if (parse_finite_double(it->second.get<std::string>(), value)) {
			return value;
		}
	}
	return def;
}

} // namespace ncei::detail
