#pragma once

#include <cstdlib>
#include <optional>
#include <string>

inline std::optional<std::string> get_env_var(const char* name) {
#if defined(_WIN32)
	char* raw = nullptr;
	std::size_t len = 0;
	if (_dupenv_s(&raw, &len, name) != 0 || raw == nullptr) {
		return std::nullopt;
	}
	std::string value(raw);
	std::free(raw);
	if (value.empty()) {
		return std::nullopt;
	}
	return value;
#else
	const char* raw = std::getenv(name);
	if (raw == nullptr || raw[0] == '\0') {
		return std::nullopt;
	}
	return std::string(raw);
#endif
}
