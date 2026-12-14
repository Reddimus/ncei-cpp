#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ncei::detail {

inline std::string encode(std::string_view value) {
	constexpr char hex[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(value.size());
	for (unsigned char c : value) {
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
			c == '-' || c == '_' || c == '.' || c == '~') {
			out += static_cast<char>(c);
		} else {
			const unsigned int byte = static_cast<unsigned int>(c);
			out += '%';
			out += hex[byte >> 4U];
			out += hex[byte & 15U];
		}
	}
	return out;
}

/// Encode each item independently while preserving literal comma separators.
inline std::string encode_csv(const std::vector<std::string>& items) {
	std::string out;
	for (std::size_t i = 0; i < items.size(); ++i) {
		if (i != 0) {
			out += ',';
		}
		out += encode(items[i]);
	}
	return out;
}

/// Split on literal ',' and percent-encode each component, keeping separators unencoded.
inline std::string encode_csv_string(std::string_view csv) {
	std::string out;
	out.reserve(csv.size());
	std::size_t start = 0;
	while (true) {
		const std::size_t comma = csv.find(',', start);
		if (comma == std::string_view::npos) {
			out += encode(csv.substr(start));
			break;
		}
		out += encode(csv.substr(start, comma - start));
		out += ',';
		start = comma + 1;
	}
	return out;
}

} // namespace ncei::detail
