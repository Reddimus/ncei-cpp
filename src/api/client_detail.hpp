#pragma once

#include "ncei/error.hpp"
#include "ncei/http_client.hpp"
#include "ncei/retry.hpp"

#include <cstdint>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../url.hpp"

namespace ncei::detail {

template <typename Impl>
[[nodiscard]] HttpClient& require_http(std::unique_ptr<Impl>& impl) {
	if (!impl) {
		throw std::logic_error("Moved-from client");
	}
	return impl->http;
}

template <typename Impl>
[[nodiscard]] const HttpClient& require_http(const std::unique_ptr<Impl>& impl) {
	if (!impl) {
		throw std::logic_error("Moved-from client");
	}
	return impl->http;
}

[[nodiscard]] inline Result<HttpResponse> check_http_ok(Result<HttpResponse> response) {
	if (!response) {
		return std::unexpected(response.error());
	}
	if (response->status_code != 200) {
		return std::unexpected(Error::from_response(*response));
	}
	return response;
}

template <typename Impl>
[[nodiscard]] Result<HttpResponse> get_with_retry(const std::unique_ptr<Impl>& impl,
												  std::string_view path) {
	if (!impl) {
		return std::unexpected(Error::network("Client not initialized"));
	}
	return with_retry([&] { return impl->http.get(path); }, impl->retry);
}

template <typename T, typename Parser>
[[nodiscard]] Result<T> parse_http_body(Result<HttpResponse> response, Parser&& parser) {
	Result<HttpResponse> ok = check_http_ok(std::move(response));
	if (!ok) {
		return std::unexpected(ok.error());
	}
	T out{};
	Result<void> ec = parser(ok->body, out);
	if (!ec) {
		return std::unexpected(ec.error());
	}
	return out;
}

class QueryBuilder {
public:
	explicit QueryBuilder(std::string_view base) : url_(base) {
		url_.reserve(url_.size() + 256);
		sep_ = url_.contains('?') ? '&' : '?';
	}

	void add_raw(std::string_view key, std::string_view value) {
		std::back_insert_iterator<std::string> out(url_);
		std::format_to(out, "{}{}={}", sep_, key, value);
		sep_ = '&';
	}

	void add_encoded(std::string_view key, std::string_view value) { add_raw(key, encode(value)); }

	void add_int(std::string_view key, std::int32_t value) {
		std::back_insert_iterator<std::string> out(url_);
		std::format_to(out, "{}{}={}", sep_, key, value);
		sep_ = '&';
	}

	void add_bool(std::string_view key, bool value) { add_raw(key, value ? "true" : "false"); }

	void add_csv(std::string_view key, const std::vector<std::string>& items) {
		if (!items.empty()) {
			add_raw(key, encode_csv(items));
		}
	}

	void add_csv_string(std::string_view key, std::string_view value) {
		add_raw(key, encode_csv_string(value));
	}

	void add_opt(std::string_view key, const std::optional<std::string>& value) {
		if (value) {
			add_encoded(key, *value);
		}
	}

	void add_opt_int(std::string_view key, const std::optional<std::int32_t>& value) {
		if (value) {
			add_int(key, *value);
		}
	}

	void add_opt_bool(std::string_view key, const std::optional<bool>& value) {
		if (value) {
			add_bool(key, *value);
		}
	}

	void add_opt_csv(std::string_view key, const std::optional<std::vector<std::string>>& items) {
		if (items) {
			add_csv(key, *items);
		}
	}

	void add_opt_csv_string(std::string_view key, const std::optional<std::string>& value) {
		if (value) {
			add_csv_string(key, *value);
		}
	}

	[[nodiscard]] std::string finish() && { return std::move(url_); }

private:
	std::string url_;
	char sep_{'?'};
};

} // namespace ncei::detail
