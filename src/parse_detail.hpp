#pragma once

#include <cctype>
#include <cerrno>
#include <charconv>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <string_view>

#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000 && defined(__APPLE__)
#include <xlocale.h>
#endif

namespace ncei::detail {

[[nodiscard]] inline std::string_view trim_view(std::string_view s) noexcept {
	const std::size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string_view::npos) {
		return {};
	}
	const std::size_t b = s.find_last_not_of(" \t\r\n");
	return {s.data() + a, b - a + 1};
}

[[nodiscard]] inline bool iequals(std::string_view a, std::string_view b) noexcept {
	if (a.size() != b.size()) {
		return false;
	}
	for (std::size_t i = 0; i < a.size(); ++i) {
		if (std::tolower(static_cast<unsigned char>(a[i])) !=
			std::tolower(static_cast<unsigned char>(b[i]))) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] inline bool icontains(std::string_view haystack, std::string_view needle) noexcept {
	if (needle.empty()) {
		return true;
	}
	if (needle.size() > haystack.size()) {
		return false;
	}
	for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
		if (iequals({haystack.data() + i, needle.size()}, needle)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] inline bool is_ascii_decimal_float(std::string_view s) noexcept {
	std::size_t pos = 0;
	if (pos < s.size() && s[pos] == '-') {
		++pos;
	}
	std::size_t mantissa_digits = 0;
	while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
		++mantissa_digits;
		++pos;
	}
	if (pos < s.size() && s[pos] == '.') {
		++pos;
		while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
			++mantissa_digits;
			++pos;
		}
	}
	if (mantissa_digits == 0) {
		return false;
	}
	if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
		++pos;
		if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) {
			++pos;
		}
		std::size_t exp_digits = 0;
		while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
			++exp_digits;
			++pos;
		}
		if (exp_digits == 0) {
			return false;
		}
	}
	return pos == s.size();
}

/// Strict finite double parser: trims whitespace, accepts one leading '+',
/// rejects NaN/Inf, trailing garbage, and repeated signs.
[[nodiscard]] inline bool parse_finite_double(std::string_view raw, double& out) noexcept {
	std::string_view text = trim_view(raw);
	if (text.empty()) {
		return false;
	}
	if (text.starts_with('+')) {
		text.remove_prefix(1);
		if (text.empty() || text.starts_with('+') || text.starts_with('-')) {
			return false;
		}
	}
	double value = 0.0;
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000
	if (!is_ascii_decimal_float(text)) {
		return false;
	}
	const auto parse_cstr = [&](const char* cstr, std::size_t len,
								double& parsed_val) noexcept -> bool {
		errno = 0;
		char* end = nullptr;
#if defined(__APPLE__) || defined(__unix__) || defined(__linux__)
		struct CNumericLocale {
			locale_t handle{newlocale(LC_NUMERIC_MASK, "C", nullptr)};
			~CNumericLocale() {
				if (handle != nullptr) {
					freelocale(handle);
				}
			}
			CNumericLocale() = default;
			CNumericLocale(const CNumericLocale&) = delete;
			CNumericLocale& operator=(const CNumericLocale&) = delete;
		};
		static const CNumericLocale kCLocale;
		parsed_val = kCLocale.handle != nullptr ? strtod_l(cstr, &end, kCLocale.handle)
												: std::strtod(cstr, &end);
#else
		parsed_val = std::strtod(cstr, &end);
#endif
		return errno == 0 && end == cstr + len && std::isfinite(parsed_val);
	};
	if (text.size() < 128) {
		char buf[128]{};
		for (std::size_t i = 0; i < text.size(); ++i) {
			buf[i] = text[i];
		}
		buf[text.size()] = '\0';
		if (!parse_cstr(buf, text.size(), value)) {
			return false;
		}
	} else {
		try {
			const std::string copy(text);
			if (!parse_cstr(copy.c_str(), copy.size(), value)) {
				return false;
			}
		} catch (...) {
			return false;
		}
	}
#else
	const std::from_chars_result parsed =
		std::from_chars(text.data(), text.data() + text.size(), value);
	if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
		!std::isfinite(value)) {
		return false;
	}
#endif
	out = value;
	return true;
}

} // namespace ncei::detail
