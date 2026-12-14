#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace ncei {

struct HttpResponse;

/// Error codes for NCEI SDK operations
enum class ErrorCode : std::uint8_t {
	Ok = 0,
	NetworkError,
	RateLimited,
	QuotaExceeded,
	ServerError,
	NotFound,
	InvalidRequest,
	ParseError,
	CacheError,
	Unknown
};

/// Convert ErrorCode to string
[[nodiscard]] constexpr std::string_view to_string(ErrorCode code) noexcept {
	switch (code) {
		case ErrorCode::Ok:
			return "Ok";
		case ErrorCode::NetworkError:
			return "NetworkError";
		case ErrorCode::RateLimited:
			return "RateLimited";
		case ErrorCode::QuotaExceeded:
			return "QuotaExceeded";
		case ErrorCode::ServerError:
			return "ServerError";
		case ErrorCode::NotFound:
			return "NotFound";
		case ErrorCode::InvalidRequest:
			return "InvalidRequest";
		case ErrorCode::ParseError:
			return "ParseError";
		case ErrorCode::CacheError:
			return "CacheError";
		case ErrorCode::Unknown:
			return "Unknown";
	}
	return "Unknown";
}

/// Error information returned by SDK operations.
/// Handles CDO, Data Service, and RFC 7807 error formats.
struct Error {
	ErrorCode code{ErrorCode::Ok};
	std::string message{};
	int http_status{0};
	std::string correlation_id{};
	std::string detail{};
	std::optional<std::chrono::seconds> retry_after{};

	[[nodiscard]] constexpr bool is_ok() const noexcept { return code == ErrorCode::Ok; }

	[[nodiscard]] static Error ok() { return {.code = ErrorCode::Ok, .message = ""}; }

	[[nodiscard]] static Error network(std::string msg) {
		return {.code = ErrorCode::NetworkError, .message = std::move(msg)};
	}

	[[nodiscard]] static Error parse(std::string msg) {
		return {.code = ErrorCode::ParseError, .message = std::move(msg)};
	}

	[[nodiscard]] static Error not_found(std::string msg) {
		return {.code = ErrorCode::NotFound, .message = std::move(msg)};
	}

	[[nodiscard]] static Error rate_limited(std::string msg) {
		return {.code = ErrorCode::RateLimited, .message = std::move(msg)};
	}

	[[nodiscard]] static Error quota_exceeded(std::string msg) {
		return {.code = ErrorCode::QuotaExceeded, .message = std::move(msg)};
	}

	[[nodiscard]] static Error server(std::string msg) {
		return {.code = ErrorCode::ServerError, .message = std::move(msg)};
	}

	[[nodiscard]] static Error invalid_request(std::string msg) {
		return {.code = ErrorCode::InvalidRequest, .message = std::move(msg)};
	}

	/// Create an Error from an HTTP response status code and body
	[[nodiscard]] static Error from_response(int status, const std::string& body,
											 const std::string& correlation_id = {});

	/// Create an Error from a full HttpResponse, extracting Retry-After and correlation headers
	[[nodiscard]] static Error from_response(const HttpResponse& response);
};

/// Result type for SDK operations
template <typename T>
using Result = std::expected<T, Error>;

} // namespace ncei
