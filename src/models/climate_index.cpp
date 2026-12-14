// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/climate_index.hpp"

#include "ncei/csv_parser.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../parse_detail.hpp"
#include "common_glaze_detail.hpp"

namespace ncei {

namespace {

bool parse_climate_value(std::string_view raw, double& out) noexcept {
	const std::string_view t = detail::trim_view(raw);
	if (t.empty() || t == "***" || t == "-9999" || t == "-99.99" || t == "NA") {
		return false;
	}
	return detail::parse_finite_double(t, out);
}

bool parse_json_climate_scalar(const glz::generic& node, double& out) {
	if (node.is_string()) {
		return parse_climate_value(node.get<std::string>(), out);
	}
	if (node.is_number()) {
		const double v = node.get<double>();
		if (!std::isfinite(v)) {
			return false;
		}
		out = v;
		return true;
	}
	return false;
}

int header_index(const std::vector<std::string>& header, std::string_view name) noexcept {
	for (std::size_t i = 0; i < header.size(); ++i) {
		if (detail::trim_view(header[i]) == name) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

void append_padded_part(std::string& period, std::string_view raw) {
	const std::string_view part = detail::trim_view(raw);
	if (part.size() == 1) {
		period += "-0";
		period += part;
	} else if (!part.empty()) {
		period += '-';
		period += part;
	}
}

} // namespace

Result<void> deserialize_cag_series(std::string_view body, CagSeries& out) {
	CagSeries parsed{};
	glz::generic root{};
	const glz::error_ctx ec = glz::read<detail::kReadOpts>(root, body);
	if (ec || !root.is_object()) {
		return std::unexpected(Error::parse("CAG: invalid JSON"));
	}
	const glz::generic::object_t& o = root.get_object();

	const glz::generic::object_t::const_iterator dit = o.find("description");
	if (dit != o.end() && dit->second.is_object()) {
		parsed.title = detail::get_string(dit->second, "title");
		parsed.units = detail::get_string(dit->second, "units");
		parsed.base_period = detail::get_string(dit->second, "base_period");
	}

	const glz::generic::object_t::const_iterator data = o.find("data");
	if (data == o.end() || !data->second.is_object()) {
		return std::unexpected(Error::parse("CAG: no data object"));
	}
	for (const auto& [period, node] : data->second.get_object()) {
		double v = 0.0;
		bool ok = parse_json_climate_scalar(node, v);
		if (!ok && node.is_object()) {
			// Current NCEI CAG envelope wraps each year's value under "departure".
			const glz::generic::object_t& inner = node.get_object();
			const glz::generic::object_t::const_iterator dep = inner.find("departure");
			if (dep != inner.end()) {
				ok = parse_json_climate_scalar(dep->second, v);
			}
		}
		if (ok) {
			parsed.data.push_back(ClimatePoint{.period = period, .value = v});
		}
	}
	if (parsed.data.empty()) {
		return std::unexpected(Error::parse("CAG: empty data series"));
	}
	out = std::move(parsed);
	return {};
}

Result<void> deserialize_gistemp_csv(std::string_view body, GistempSeries& out) {
	GistempSeries parsed{};
	const DelimitedParser parser(DelimitedParser::Delimiter::Comma);
	const std::vector<std::vector<std::string>> rows = parser.parse(body);

	int year_col = -1;
	int jd_col = -1;
	bool in_data = false;
	for (const std::vector<std::string>& row : rows) {
		if (row.empty()) {
			continue;
		}
		if (!in_data) {
			const int yc = header_index(row, "Year");
			const int jc = header_index(row, "J-D");
			if (yc >= 0 && jc >= 0) {
				year_col = yc;
				jd_col = jc;
				in_data = true;
			}
			continue;
		}
		if (row.size() <= static_cast<std::size_t>(std::max(year_col, jd_col))) {
			continue;
		}
		const std::string_view yr = detail::trim_view(row[static_cast<std::size_t>(year_col)]);
		if (yr.empty() || !std::isdigit(static_cast<unsigned char>(yr[0]))) {
			continue; // repeated header / banner rows
		}
		double v = 0.0;
		if (parse_climate_value(row[static_cast<std::size_t>(jd_col)], v)) {
			parsed.annual.push_back(ClimatePoint{.period = std::string(yr), .value = v});
		}
	}
	if (parsed.annual.empty()) {
		return std::unexpected(Error::parse("GISTEMP: no annual J-D values"));
	}
	out = std::move(parsed);
	return {};
}

Result<void> deserialize_nsidc_sea_ice_csv(std::string_view body, bool monthly, SeaIceSeries& out) {
	SeaIceSeries parsed{};
	parsed.monthly = monthly;
	const DelimitedParser parser(DelimitedParser::Delimiter::Comma);
	const std::vector<std::vector<std::string>> rows = parser.parse(body);
	if (rows.empty()) {
		return std::unexpected(Error::parse("NSIDC: empty CSV"));
	}

	const std::vector<std::string>& header = rows.front();
	const int yi = header_index(header, monthly ? "year" : "Year");
	const int ext = header_index(header, monthly ? "extent" : "Extent");
	const int mi = header_index(header, monthly ? "mo" : "Month");
	const int di = header_index(header, "Day");
	if (yi < 0 || ext < 0) {
		return std::unexpected(Error::parse("NSIDC: unrecognized CSV header"));
	}

	for (std::size_t r = 1; r < rows.size(); ++r) {
		const std::vector<std::string>& row = rows[r];
		if (row.size() <= static_cast<std::size_t>(std::max(yi, ext))) {
			continue;
		}
		double extent = 0.0;
		if (!parse_climate_value(row[static_cast<std::size_t>(ext)], extent) || extent <= 0.0) {
			continue;
		}
		const std::string_view y = detail::trim_view(row[static_cast<std::size_t>(yi)]);
		if (y.empty()) {
			continue;
		}
		std::string period(y);
		if (mi >= 0 && std::cmp_greater(row.size(), mi)) {
			append_padded_part(period, row[static_cast<std::size_t>(mi)]);
		}
		if (!monthly && di >= 0 && std::cmp_greater(row.size(), di)) {
			append_padded_part(period, row[static_cast<std::size_t>(di)]);
		}
		parsed.extent.push_back(ClimatePoint{.period = std::move(period), .value = extent});
	}
	if (parsed.extent.empty()) {
		return std::unexpected(Error::parse("NSIDC: no usable extent rows"));
	}
	out = std::move(parsed);
	return {};
}

} // namespace ncei
