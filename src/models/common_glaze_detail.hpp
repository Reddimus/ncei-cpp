// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT
#pragma once

/// @file common_glaze_detail.hpp
/// @brief Internal Glaze helpers shared across model translation units
///
/// NOT a public API. Lives under `src/models/` (NOT under `include/`) so it
/// is never installed.

#include "ncei/error.hpp"

#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <string>
#include <string_view>
#include <utility>

#include "../json.hpp"

namespace ncei::detail {

/// Bounded Glaze read into a fresh T, replacing `out` only on success.
template <typename T>
[[nodiscard]] Result<void> deserialize_glaze(std::string_view body, T& out) {
	T parsed{};
	const glz::error_ctx ec = glz::read<kReadOpts>(parsed, body);
	if (ec) {
		return std::unexpected(Error::parse(glz::format_error(ec, body)));
	}
	out = std::move(parsed);
	return {};
}

/// Null-safe string extraction from a glz::generic object. Returns "" if
/// the key is missing or the value is null/non-string.
[[nodiscard]] std::string get_string(const glz::generic& obj, const char* key);

/// Null-safe finite double extraction. Accepts JSON numbers and strict numeric strings;
/// returns `def` if missing, null, non-finite, or unparseable.
[[nodiscard]] double get_double(const glz::generic& obj, const char* key, double def = 0.0);

} // namespace ncei::detail
