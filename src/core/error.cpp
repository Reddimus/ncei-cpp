// Copyright (c) 2026 PredictionMarketsAI
// SPDX-License-Identifier: MIT

#include "ncei/error.hpp"

#include "ncei/http_client.hpp"
#include "ncei/retry.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "../json.hpp"
#include "../parse_detail.hpp"

namespace ncei {

namespace {

bool parse_uint(std::string_view s, unsigned& out) noexcept {
	if (s.empty()) {
		return false;
	}
	unsigned value = 0;
	const std::from_chars_result res = std::from_chars(s.data(), s.data() + s.size(), value);
	if (res.ec != std::errc{} || res.ptr != s.data() + s.size()) {
		return false;
	}
	out = value;
	return true;
}

std::optional<unsigned> parse_http_month(std::string_view token) noexcept {
	static constexpr std::array<std::string_view, 12> kMonths = {
		"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
	};
	for (std::size_t i = 0; i < kMonths.size(); ++i) {
		if (token == kMonths[i]) {
			return static_cast<unsigned>(i + 1);
		}
	}
	return std::nullopt;
}

bool is_http_weekday(std::string_view token) noexcept {
	static constexpr std::array<std::string_view, 7> kDays = {
		"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
	};
	return std::ranges::any_of(kDays,
							   [token](std::string_view day) noexcept { return day == token; });
}

/// Parse RFC 9110 IMF-fixdate: "Sun, 06 Nov 1994 08:49:37 GMT"
std::optional<std::chrono::seconds> parse_imf_fixdate(std::string_view value) noexcept {
	const auto slice = [value](std::size_t pos, std::size_t count) noexcept -> std::string_view {
		return {value.data() + pos, count};
	};
	if (value.size() != 29 || !is_http_weekday(slice(0, 3)) || value[3] != ',' || value[4] != ' ' ||
		value[7] != ' ' || value[11] != ' ' || value[16] != ' ' || value[19] != ':' ||
		value[22] != ':' || slice(25, 4) != " GMT") {
		return std::nullopt;
	}
	unsigned day = 0;
	unsigned year = 0;
	unsigned hour = 0;
	unsigned minute = 0;
	unsigned second = 0;
	const std::optional<unsigned> month = parse_http_month(slice(8, 3));
	if (!month || !parse_uint(slice(5, 2), day) || !parse_uint(slice(12, 4), year) ||
		!parse_uint(slice(17, 2), hour) || !parse_uint(slice(20, 2), minute) ||
		!parse_uint(slice(23, 2), second)) {
		return std::nullopt;
	}
	if (hour > 23 || minute > 59 || second > 59) {
		return std::nullopt;
	}
	const std::chrono::year_month_day ymd{std::chrono::year{static_cast<int>(year)},
										  std::chrono::month{*month}, std::chrono::day{day}};
	if (!ymd.ok()) {
		return std::nullopt;
	}
	const std::chrono::sys_seconds target = std::chrono::sys_days{ymd} + std::chrono::hours{hour} +
											std::chrono::minutes{minute} +
											std::chrono::seconds{second};
	const std::chrono::sys_seconds now =
		std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
	if (target <= now) {
		return std::chrono::seconds::zero();
	}
	return target - now;
}

bool extract_string_into(const glz::generic::object_t& obj, const char* key, std::string& out) {
	const glz::generic::object_t::const_iterator it = obj.find(key);
	if (it == obj.end() || !it->second.is_string()) {
		return false;
	}
	out = it->second.get<std::string>();
	return true;
}

void append_detail(std::string& detail, std::string_view fragment) {
	if (fragment.empty()) {
		return;
	}
	if (!detail.empty()) {
		detail += "; ";
	}
	detail += fragment;
}

void populate_message_from_generic(const glz::generic& root, Error& err) {
	if (!root.is_object()) {
		return;
	}
	const glz::generic::object_t& obj = root.get_object();

	// CDO format: {"status":"400","message":"Invalid token"}
	if (obj.find("status") != obj.end() && extract_string_into(obj, "message", err.message)) {
		return;
	}

	// Data Service format: {"errorMessage":"Bad request","errors":[...]}
	if (extract_string_into(obj, "errorMessage", err.message)) {
		const glz::generic::object_t::const_iterator errs_it = obj.find("errors");
		if (errs_it != obj.end() && errs_it->second.is_array()) {
			for (const glz::generic& entry : errs_it->second.get_array()) {
				if (entry.is_string()) {
					append_detail(err.detail, entry.get<std::string>());
				} else if (entry.is_object()) {
					std::string text;
					if (extract_string_into(entry.get_object(), "details", text) ||
						extract_string_into(entry.get_object(), "message", text)) {
						append_detail(err.detail, text);
					}
				}
			}
		}
		return;
	}

	// RFC 7807 Problem Details fallback
	extract_string_into(obj, "title", err.message);
	extract_string_into(obj, "detail", err.detail);
	if (err.correlation_id.empty()) {
		extract_string_into(obj, "correlationId", err.correlation_id);
	}
}

std::string find_correlation_header(const HttpResponse& response) {
	for (const std::pair<std::string, std::string>& header : response.headers) {
		if (detail::iequals(header.first, "X-Correlation-Id") ||
			detail::iequals(header.first, "X-Request-Id")) {
			return header.second;
		}
	}
	return {};
}

} // namespace

std::optional<std::chrono::seconds> parse_retry_after(std::string_view value) noexcept {
	const std::string_view trimmed = detail::trim_view(value);
	if (trimmed.empty()) {
		return std::nullopt;
	}
	if (trimmed.front() >= '0' && trimmed.front() <= '9') {
		std::int64_t seconds = 0;
		const std::from_chars_result res =
			std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), seconds);
		if (res.ec == std::errc{} && res.ptr == trimmed.data() + trimmed.size() && seconds >= 0) {
			return std::chrono::seconds{seconds};
		}
		return std::nullopt;
	}
	return parse_imf_fixdate(trimmed);
}

std::optional<std::chrono::seconds> parse_retry_after(const HttpResponse& response) noexcept {
	for (const std::pair<std::string, std::string>& header : response.headers) {
		if (detail::iequals(header.first, "Retry-After")) {
			return parse_retry_after(header.second);
		}
	}
	return std::nullopt;
}

bool is_daily_quota_response(int status_code, std::string_view body) noexcept {
	if (status_code != 429) {
		return false;
	}
	return detail::icontains(body, "daily") || detail::icontains(body, "per day") ||
		   detail::icontains(body, "quota");
}

Error Error::from_response(int status, const std::string& body, const std::string& correlation_id) {
	Error err;
	err.http_status = status;
	err.correlation_id = correlation_id;

	if (status == 404) {
		err.code = ErrorCode::NotFound;
	} else if (status == 400) {
		err.code = ErrorCode::InvalidRequest;
	} else if (status == 429) {
		err.code = is_daily_quota_response(status, body) ? ErrorCode::QuotaExceeded
														 : ErrorCode::RateLimited;
	} else if (status >= 500) {
		err.code = ErrorCode::ServerError;
	} else {
		err.code = ErrorCode::Unknown;
	}

	glz::generic root{};
	const glz::error_ctx ec = glz::read<detail::kReadOpts>(root, body);
	if (!ec) {
		populate_message_from_generic(root, err);
	} else {
		err.message = body.substr(0, 256);
	}

	if (err.message.empty()) {
		if (err.code == ErrorCode::QuotaExceeded) {
			err.message = "HTTP 429: daily request quota exceeded";
		} else if (err.code == ErrorCode::RateLimited) {
			err.message = "HTTP 429: rate limit exceeded";
		} else {
			err.message = "HTTP " + std::to_string(status);
		}
	}

	if (err.code == ErrorCode::QuotaExceeded) {
		append_detail(err.detail, "CDO daily token quota resets at 00:00 UTC");
	}

	return err;
}

Error Error::from_response(const HttpResponse& response) {
	Error err =
		from_response(response.status_code, response.body, find_correlation_header(response));
	const std::optional<std::chrono::seconds> retry_after = parse_retry_after(response);
	if (retry_after) {
		err.retry_after = retry_after;
		append_detail(err.detail, "Retry-After: " + std::to_string(retry_after->count()) + "s");
	}
	return err;
}

} // namespace ncei
