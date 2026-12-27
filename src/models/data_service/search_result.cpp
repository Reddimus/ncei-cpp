// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/models/data_service/search_result.hpp"

#include "ncei/models/common.hpp"

#include <algorithm>
#include <cmath>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../parse_detail.hpp"
#include "../common_glaze_detail.hpp"

template <>
struct glz::meta<ncei::DatasetSearchResult> {
	using T = ncei::DatasetSearchResult;
	static constexpr auto value = // auto-ok: glz::object returns unspellable tuple
		object("uid", &T::uid, "name", &T::name, "description", &T::description, "startDate",
			   &T::start_date, "endDate", &T::end_date, "dataTypes", &T::data_types);
};

namespace ncei {
namespace {

bool extract_finite_double(const glz::generic& node, double& out) {
	if (node.is_number()) {
		const double value = node.get<double>();
		if (std::isfinite(value)) {
			out = value;
			return true;
		}
		return false;
	}
	if (node.is_string()) {
		return detail::parse_finite_double(node.get<std::string>(), out);
	}
	return false;
}

Result<bool> read_first_double(const glz::generic::object_t& obj,
							   std::initializer_list<const char*> keys, double& out) {
	bool found = false;
	for (const char* key : keys) {
		const glz::generic::object_t::const_iterator it = obj.find(key);
		if (it == obj.end() || it->second.is_null()) {
			continue;
		}
		double value = 0.0;
		if (!extract_finite_double(it->second, value)) {
			return std::unexpected(
				Error::parse(std::string("Expected finite number for field '") + key + "'"));
		}
		if (!found) {
			out = value;
			found = true;
		}
	}
	return found;
}

Result<bool> read_first_string(const glz::generic::object_t& obj,
							   std::initializer_list<const char*> keys, std::string& out) {
	bool found = false;
	for (const char* key : keys) {
		const glz::generic::object_t::const_iterator it = obj.find(key);
		if (it == obj.end() || it->second.is_null()) {
			continue;
		}
		if (!it->second.is_string()) {
			return std::unexpected(
				Error::parse(std::string("Expected string value for field '") + key + "'"));
		}
		if (!found) {
			out = it->second.get<std::string>();
			found = true;
		}
	}
	return found;
}

bool read_geojson_point(const glz::generic& coords, DataSearchResult& out) {
	if (!coords.is_array()) {
		return false;
	}
	const glz::generic::array_t& arr = coords.get_array();
	return arr.size() >= 2 && extract_finite_double(arr[0], out.longitude) &&
		   extract_finite_double(arr[1], out.latitude);
}

Result<void> read_location(const glz::generic& location, DataSearchResult& out) {
	if (!location.is_object()) {
		return std::unexpected(Error::parse("Expected object for field 'location'"));
	}
	const glz::generic::object_t& obj = location.get_object();
	const glz::generic::object_t::const_iterator type = obj.find("type");
	const bool typed = type != obj.end() && !type->second.is_null();
	if (typed) {
		if (!type->second.is_string()) {
			return std::unexpected(Error::parse("Expected string for field 'location.type'"));
		}
		if (!detail::iequals(type->second.get<std::string>(), "point")) {
			return {}; // Non-point geometries can still supply a top-level centroid.
		}
	}
	const glz::generic::object_t::const_iterator coords = obj.find("coordinates");
	if (!typed) {
		if (coords == obj.end() || coords->second.is_null()) {
			return {};
		}
		// Older responses can omit the geometry type on polygon arrays.
		if (coords->second.is_array() && !coords->second.get_array().empty() &&
			coords->second.get_array().front().is_array()) {
			return {};
		}
	}
	if (coords == obj.end() || !read_geojson_point(coords->second, out)) {
		return std::unexpected(Error::parse("Expected [longitude, latitude] for point location"));
	}
	return {};
}

Result<void> populate_data_search_result(const glz::generic& node, DataSearchResult& out) {
	if (!node.is_object()) {
		return std::unexpected(Error::parse("Expected JSON object for DataSearchResult"));
	}
	const glz::generic::object_t& obj = node.get_object();

	const glz::generic::object_t* first_station = nullptr;
	const glz::generic::object_t::const_iterator stations_it = obj.find("stations");
	if (stations_it != obj.end() && !stations_it->second.is_null()) {
		if (!stations_it->second.is_array()) {
			return std::unexpected(Error::parse("Expected array for field 'stations'"));
		}
		const glz::generic::array_t& stations = stations_it->second.get_array();
		if (!stations.empty() && !stations.front().is_null()) {
			if (!stations.front().is_object()) {
				return std::unexpected(Error::parse("Expected object entry in 'stations' array"));
			}
			first_station = &stations.front().get_object();
		}
	}

	DataSearchResult parsed{};
	if (first_station != nullptr) {
		const Result<bool> st_id =
			read_first_string(*first_station, {"id", "station"}, parsed.station_id);
		if (!st_id) {
			return std::unexpected(st_id.error());
		}
		const Result<bool> st_name =
			read_first_string(*first_station, {"name", "station_name"}, parsed.station_name);
		if (!st_name) {
			return std::unexpected(st_name.error());
		}
	}

	std::string top_id;
	const Result<bool> has_top_id = read_first_string(obj, {"station", "id"}, top_id);
	if (!has_top_id) {
		return std::unexpected(has_top_id.error());
	}
	if (parsed.station_id.empty()) {
		parsed.station_id = std::move(top_id);
	}

	std::string top_name;
	const Result<bool> has_top_name = read_first_string(obj, {"station_name", "name"}, top_name);
	if (!has_top_name) {
		return std::unexpected(has_top_name.error());
	}
	if (parsed.station_name.empty()) {
		parsed.station_name = std::move(top_name);
	}

	// Read fallbacks first so a higher-priority field never masks malformed input.
	const glz::generic::object_t::const_iterator location = obj.find("location");
	if (location != obj.end() && !location->second.is_null()) {
		const Result<void> loc = read_location(location->second, parsed);
		if (!loc) {
			return loc;
		}
	}
	const glz::generic::object_t::const_iterator centroid = obj.find("centroid");
	if (centroid != obj.end() && !centroid->second.is_null() &&
		!read_geojson_point(centroid->second, parsed)) {
		return std::unexpected(Error::parse("Expected [longitude, latitude] for centroid"));
	}
	const Result<bool> has_lat = read_first_double(obj, {"latitude", "lat"}, parsed.latitude);
	if (!has_lat) {
		return std::unexpected(has_lat.error());
	}
	const Result<bool> has_lon = read_first_double(obj, {"longitude", "lon"}, parsed.longitude);
	if (!has_lon) {
		return std::unexpected(has_lon.error());
	}

	if (first_station != nullptr) {
		const Result<bool> st_elev =
			read_first_double(*first_station, {"elevation"}, parsed.elevation);
		if (!st_elev) {
			return std::unexpected(st_elev.error());
		}
	}
	const Result<bool> has_elev = read_first_double(obj, {"elevation"}, parsed.elevation);
	if (!has_elev) {
		return std::unexpected(has_elev.error());
	}

	const Result<bool> min_ok = read_first_string(obj, {"mindate", "startDate"}, parsed.min_date);
	if (!min_ok) {
		return std::unexpected(min_ok.error());
	}
	const Result<bool> max_ok = read_first_string(obj, {"maxdate", "endDate"}, parsed.max_date);
	if (!max_ok) {
		return std::unexpected(max_ok.error());
	}
	const Result<bool> cov_ok =
		read_first_double(obj, {"datacoverage", "coverage"}, parsed.data_coverage);
	if (!cov_ok) {
		return std::unexpected(cov_ok.error());
	}

	out = std::move(parsed);
	return {};
}

Result<void> parse_search_result_array(const glz::generic::array_t& arr,
									   std::vector<DataSearchResult>& out) {
	std::vector<DataSearchResult> parsed;
	// Allocate beyond the first page only as records pass validation.
	parsed.reserve(std::min(arr.size(), std::size_t{1024}));
	for (const glz::generic& item : arr) {
		DataSearchResult entry;
		const Result<void> res = populate_data_search_result(item, entry);
		if (!res) {
			return res;
		}
		parsed.push_back(std::move(entry));
	}
	out = std::move(parsed);
	return {};
}

} // namespace

Result<void> deserialize_data_search_result(std::string_view body, DataSearchResult& out) {
	glz::generic root{};
	const glz::error_ctx ec = glz::read<detail::kReadOpts>(root, body);
	if (ec) {
		return std::unexpected(Error::parse(glz::format_error(ec, body)));
	}
	return populate_data_search_result(root, out);
}

Result<void> deserialize_data_search_results(std::string_view body,
											 std::vector<DataSearchResult>& out) {
	glz::generic root{};
	const glz::error_ctx ec = glz::read<detail::kReadOpts>(root, body);
	if (ec) {
		return std::unexpected(Error::parse(glz::format_error(ec, body)));
	}
	if (root.is_array()) {
		return parse_search_result_array(root.get_array(), out);
	}
	if (!root.is_object()) {
		return std::unexpected(Error::parse("Expected JSON object or array for search results"));
	}
	const glz::generic::object_t& obj = root.get_object();
	const glz::generic::object_t::const_iterator results_it = obj.find("results");
	if (results_it == obj.end() || results_it->second.is_null()) {
		out.clear();
		return {};
	}
	if (!results_it->second.is_array()) {
		return std::unexpected(Error::parse("Expected 'results' array in search response"));
	}
	return parse_search_result_array(results_it->second.get_array(), out);
}

Result<void> deserialize_dataset_search_result(std::string_view body, DatasetSearchResult& out) {
	return detail::deserialize_glaze(body, out);
}

} // namespace ncei
