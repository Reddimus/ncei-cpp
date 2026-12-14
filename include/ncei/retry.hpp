#pragma once

#include "ncei/error.hpp"
#include "ncei/http_client.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <thread>

namespace ncei {

/// Retry policy configuration
/// Fields ordered for minimal padding; narrowed types reduce cache footprint.
struct RetryPolicy {
	std::chrono::milliseconds initial_delay{200};
	std::chrono::milliseconds max_delay{30000};
	double backoff_multiplier{2.0};
	double jitter_factor{0.1};	  // Random jitter as fraction of delay
	std::uint8_t max_attempts{3}; // max 255 attempts (UINT8_MAX)
	bool retry_on_network_error{true};
	bool retry_on_rate_limit{true};
	bool retry_on_server_error{true}; // 5xx errors
	bool respect_retry_after{true};	  // Honor HTTP Retry-After header (capped at max_delay)
};

/// Result of a retry operation
/// Reordered for optimal packing.
struct RetryResult {
	std::chrono::milliseconds total_delay;
	std::uint8_t attempts_made; // max 255 attempts
	bool succeeded;
};

/// Parse an HTTP Retry-After header value (delta-seconds or IMF-fixdate) into seconds.
[[nodiscard]] std::optional<std::chrono::seconds>
parse_retry_after(std::string_view value) noexcept;

/// Extract and parse the Retry-After header from an HttpResponse (case-insensitive).
[[nodiscard]] std::optional<std::chrono::seconds>
parse_retry_after(const HttpResponse& response) noexcept;

/// True when an HTTP 429 response indicates daily quota exhaustion rather than burst throttling.
[[nodiscard]] bool is_daily_quota_response(int status_code, std::string_view body) noexcept;

/// Determines if a response should be retried
[[nodiscard]] inline bool should_retry(const HttpResponse& response,
									   const RetryPolicy& policy) noexcept {
	if (response.status_code == 429) {
		if (is_daily_quota_response(response.status_code, response.body)) {
			return false;
		}
		return policy.retry_on_rate_limit;
	}
	if (policy.retry_on_server_error && response.status_code >= 500 && response.status_code < 600) {
		return true;
	}
	return false;
}

/// Determines if an error should be retried
[[nodiscard]] inline bool should_retry(const Error& error, const RetryPolicy& policy) noexcept {
	if (policy.retry_on_network_error && error.code == ErrorCode::NetworkError) {
		return true;
	}
	return false;
}

/// Calculate delay for a retry attempt with exponential backoff and jitter
[[nodiscard]] inline std::chrono::milliseconds calculate_retry_delay(std::uint8_t attempt,
																	 const RetryPolicy& policy) {
	const std::chrono::milliseconds maximum =
		std::max(policy.max_delay, std::chrono::milliseconds::zero());
	const double max_ms = static_cast<double>(maximum.count());
	double delay_ms = static_cast<double>(
		std::clamp(policy.initial_delay, std::chrono::milliseconds::zero(), maximum).count());
	const double multiplier =
		std::isfinite(policy.backoff_multiplier) ? std::max(policy.backoff_multiplier, 0.0) : 1.0;
	for (std::uint8_t i = 1; i < attempt; ++i) {
		delay_ms = std::min(delay_ms * multiplier, max_ms);
	}
	const double spread =
		std::isfinite(policy.jitter_factor) ? std::clamp(policy.jitter_factor, 0.0, 1.0) : 0.0;
	if (spread > 0.0) {
		static thread_local std::mt19937 rng{std::random_device{}()};
		std::uniform_real_distribution<double> jitter(1.0 - spread, 1.0 + spread);
		delay_ms *= jitter(rng);
	}
	// Comparing before conversion also handles overflow and rounded INT64_MAX.
	if (!std::isfinite(delay_ms) || delay_ms >= max_ms) {
		return maximum;
	}
	return std::chrono::milliseconds{static_cast<std::int64_t>(delay_ms)};
}

/// Calculate delay for a retryable HTTP response, honoring Retry-After when configured.
[[nodiscard]] inline std::chrono::milliseconds calculate_retry_delay(std::uint8_t attempt,
																	 const RetryPolicy& policy,
																	 const HttpResponse& response) {
	if (policy.respect_retry_after) {
		const std::optional<std::chrono::seconds> header_delay = parse_retry_after(response);
		if (header_delay) {
			const std::chrono::milliseconds maximum =
				std::max(policy.max_delay, std::chrono::milliseconds::zero());
			const std::chrono::seconds clamped_sec =
				std::max(*header_delay, std::chrono::seconds::zero());
			const std::chrono::seconds max_sec =
				std::chrono::duration_cast<std::chrono::seconds>(maximum);
			if (clamped_sec >= max_sec) {
				return maximum;
			}
			return std::min(std::chrono::duration_cast<std::chrono::milliseconds>(clamped_sec),
							maximum);
		}
	}
	return calculate_retry_delay(attempt, policy);
}

/// Execute an HTTP request with retry logic
template <typename Operation>
[[nodiscard]] Result<HttpResponse> with_retry(Operation&& operation, const RetryPolicy& policy) {
	for (std::uint8_t attempt = 1; attempt <= policy.max_attempts; ++attempt) {
		Result<HttpResponse> result = operation();

		if (result.has_value()) {
			// Check if we should retry based on response
			if (should_retry(*result, policy) && attempt < policy.max_attempts) {
				std::chrono::milliseconds delay = calculate_retry_delay(attempt, policy, *result);
				std::this_thread::sleep_for(delay);
				continue;
			}
			return result;
		}

		// Check if we should retry based on error
		if (should_retry(result.error(), policy) && attempt < policy.max_attempts) {
			std::chrono::milliseconds delay = calculate_retry_delay(attempt, policy);
			std::this_thread::sleep_for(delay);
			continue;
		}

		return result;
	}

	return std::unexpected(Error::network("Max retry attempts exceeded"));
}

/// HTTP client wrapper with automatic retries
class RetryingClient {
public:
	RetryingClient(HttpClient& client, RetryPolicy policy = {});

	/// Make a GET request with retries
	[[nodiscard]] Result<HttpResponse> get(std::string_view path);

	/// Get the retry policy
	[[nodiscard]] const RetryPolicy& policy() const noexcept;

	/// Set the retry policy
	void set_policy(RetryPolicy policy) noexcept;

private:
	HttpClient& client_;
	RetryPolicy policy_;
};

} // namespace ncei
