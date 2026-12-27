#include "ncei/csv_parser.hpp"

#include <cstddef>
#include <utility>

namespace ncei {
namespace {

std::string_view strip_utf8_bom(std::string_view text) noexcept {
	constexpr std::string_view kUtf8Bom("\xEF\xBB\xBF", 3);
	if (text.starts_with(kUtf8Bom)) {
		text.remove_prefix(kUtf8Bom.size());
	}
	return text;
}

std::string_view next_record(std::string_view text, std::size_t& start, char delim) noexcept {
	const std::size_t begin = start;
	std::size_t record_end = text.size();
	bool quoted = false;
	bool at_field_start = true;
	while (start < text.size()) {
		const char value = text[start++];
		if (quoted) {
			if (value == '"') {
				if (start < text.size() && text[start] == '"') {
					++start;
				} else {
					quoted = false;
				}
			}
		} else if (value == '"' && at_field_start) {
			quoted = true;
			at_field_start = false;
		} else if (value == '\n' || value == '\r') {
			record_end = start - 1;
			if (value == '\r' && start < text.size() && text[start] == '\n') {
				++start;
			}
			break;
		} else {
			at_field_start = (value == delim);
		}
	}
	return {text.data() + begin, record_end - begin};
}

} // namespace

DelimitedParser::DelimitedParser(Delimiter delim) : delimiter_(delim) {}

std::vector<std::string> DelimitedParser::parse_line(std::string_view line) const {
	std::vector<std::string> fields;
	const char delim = static_cast<char>(delimiter_);
	std::size_t i = 0;
	const std::size_t len = line.size();

	while (i <= len) {
		if (i < len && line[i] == '"') {
			++i; // skip opening quote
			std::string field;
			while (i < len) {
				if (line[i] == '"') {
					if (i + 1 < len && line[i + 1] == '"') {
						field += '"';
						i += 2;
					} else {
						++i; // closing quote
						break;
					}
				} else {
					field += line[i++];
				}
			}
			// Ignore trailing spaces/tabs before the delimiter (unless space IS the delimiter).
			std::size_t after = i;
			while (after < len && line[after] != delim &&
				   (line[after] == ' ' || line[after] == '\t')) {
				++after;
			}
			if (after < len && line[after] != delim) {
				const std::size_t next_delim = line.find(delim, after);
				const std::size_t tail_end =
					next_delim == std::string_view::npos ? len : next_delim;
				field.append(line.substr(i, tail_end - i));
				after = tail_end;
			}
			fields.push_back(std::move(field));
			if (after < len && line[after] == delim) {
				i = after + 1;
			} else {
				break;
			}
		} else {
			const std::size_t start = i;
			while (i < len && line[i] != delim) {
				++i;
			}
			fields.emplace_back(line.substr(start, i - start));
			if (i < len) {
				++i; // skip delimiter
			} else {
				break;
			}
		}
	}

	return fields;
}

std::vector<std::string> DelimitedParser::parse_header(std::string_view text) const {
	text = strip_utf8_bom(text);
	if (text.empty()) {
		return {};
	}
	std::size_t start = 0;
	return parse_line(next_record(text, start, static_cast<char>(delimiter_)));
}

std::vector<std::vector<std::string>> DelimitedParser::parse(std::string_view text) const {
	text = strip_utf8_bom(text);
	std::vector<std::vector<std::string>> rows;
	std::size_t start = 0;
	const char delim = static_cast<char>(delimiter_);
	while (start < text.size()) {
		const std::string_view record = next_record(text, start, delim);
		if (!record.empty()) {
			rows.push_back(parse_line(record));
		}
	}
	return rows;
}

} // namespace ncei
