#include "alloc_counter.hpp"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace {

std::atomic<std::uint64_t> g_alloc_count{0};
std::atomic<std::uint64_t> g_alloc_bytes{0};

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define NCEI_BENCH_SANITIZER_ACTIVE 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define NCEI_BENCH_SANITIZER_ACTIVE 1
#endif

#ifndef NCEI_BENCH_SANITIZER_ACTIVE

void* tracked_malloc(std::size_t size) noexcept {
	const std::size_t alloc_size = size == 0 ? 1 : size;
	void* ptr = std::malloc(alloc_size);
	if (ptr != nullptr) {
		g_alloc_count.fetch_add(1, std::memory_order_relaxed);
		g_alloc_bytes.fetch_add(alloc_size, std::memory_order_relaxed);
	}
	return ptr;
}

void* tracked_new(std::size_t size) {
	while (true) {
		void* ptr = tracked_malloc(size);
		if (ptr != nullptr) {
			return ptr;
		}
		std::new_handler handler = std::get_new_handler();
		if (handler == nullptr) {
			throw std::bad_alloc();
		}
		handler();
	}
}

#endif

} // namespace

namespace ncei::bench {

void reset_alloc_counters() noexcept {
	g_alloc_count.store(0, std::memory_order_relaxed);
	g_alloc_bytes.store(0, std::memory_order_relaxed);
}

AllocSnapshot read_alloc_counters() noexcept {
	return {
		.allocations = g_alloc_count.load(std::memory_order_relaxed),
		.bytes = g_alloc_bytes.load(std::memory_order_relaxed),
	};
}

} // namespace ncei::bench

#ifndef NCEI_BENCH_SANITIZER_ACTIVE

void* operator new(std::size_t size) {
	return tracked_new(size);
}

void* operator new[](std::size_t size) {
	return tracked_new(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
	return tracked_malloc(size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
	return tracked_malloc(size);
}

void operator delete(void* ptr) noexcept {
	std::free(ptr);
}

void operator delete[](void* ptr) noexcept {
	std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
	std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
	std::free(ptr);
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept {
	std::free(ptr);
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept {
	std::free(ptr);
}

#endif
