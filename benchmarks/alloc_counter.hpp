#pragma once

#include <cstdint>

namespace ncei::bench {

struct AllocSnapshot {
	std::uint64_t allocations{0};
	std::uint64_t bytes{0};
};

void reset_alloc_counters() noexcept;
[[nodiscard]] AllocSnapshot read_alloc_counters() noexcept;

} // namespace ncei::bench
