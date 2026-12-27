#include "ncei/rate_limit.hpp"

#include <chrono>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <thread>

namespace ncei {
namespace {

using namespace std::chrono_literals;
using std::chrono::steady_clock;

TEST(RateLimiterTest, DepletionAndResetRespectInitialTokens) {
	RateLimiter limiter({.max_tokens = 10, .refill_interval = 1h, .initial_tokens = 3});
	EXPECT_EQ(limiter.config().max_tokens, 10);
	EXPECT_EQ(limiter.config().initial_tokens, 3);
	EXPECT_EQ(limiter.available_tokens(), 3);
	for (int remaining = 2; remaining >= 0; --remaining) {
		ASSERT_TRUE(limiter.try_acquire());
		EXPECT_EQ(limiter.available_tokens(), remaining);
	}
	EXPECT_FALSE(limiter.try_acquire());
	EXPECT_FALSE(limiter.acquire_for(0ms));
	limiter.reset();
	EXPECT_EQ(limiter.available_tokens(), 3);
}

TEST(RateLimiterTest, AcquireForWaitsForRefill) {
	const steady_clock::time_point start = steady_clock::now();
	RateLimiter limiter({.max_tokens = 1, .refill_interval = 10ms, .initial_tokens = 0});

	ASSERT_TRUE(limiter.acquire_for(5s));
	EXPECT_GE(steady_clock::now() - start, limiter.config().refill_interval);
}

TEST(RateLimiterTest, IdleRefillsStopAtCapacity) {
	RateLimiter limiter({.max_tokens = 2, .refill_interval = 1ms, .initial_tokens = 0});

	// Wait past capacity. Extra scheduler delay cannot change the expected count.
	const RateLimiter::Config& config = limiter.config();
	std::this_thread::sleep_for((config.max_tokens + 1) * config.refill_interval);
	EXPECT_EQ(limiter.available_tokens(), 2);
	EXPECT_TRUE(limiter.try_acquire());
	EXPECT_TRUE(limiter.try_acquire());
}

TEST(RateLimiterTest, AcquireForTimesOut) {
	RateLimiter limiter({.max_tokens = 1, .refill_interval = 1h, .initial_tokens = 0});
	EXPECT_FALSE(limiter.acquire_for(1ms));
}

TEST(RateLimiterTest, DailyLimitBlocksSpareTokensUntilReset) {
	RateLimiter limiter({.max_tokens = 5,
						 .refill_interval = 1h,
						 .initial_tokens = 5,
						 .max_wait = 5s,
						 .daily_limit = 2});
	EXPECT_EQ(limiter.daily_requests_remaining(), 2);
	ASSERT_TRUE(limiter.try_acquire());
	EXPECT_EQ(limiter.daily_requests_remaining(), 1);
	ASSERT_TRUE(limiter.try_acquire());
	EXPECT_EQ(limiter.daily_requests_remaining(), 0);

	const steady_clock::time_point start = steady_clock::now();
	EXPECT_FALSE(limiter.try_acquire());
	EXPECT_FALSE(limiter.acquire());
	EXPECT_FALSE(limiter.acquire_for(5s));
	EXPECT_LT(steady_clock::now() - start, 2s);
	EXPECT_EQ(limiter.available_tokens(), 3);

	limiter.reset();
	EXPECT_EQ(limiter.daily_requests_remaining(), 2);
	EXPECT_TRUE(limiter.try_acquire());
}

TEST(RateLimiterTest, NoDailyLimitWhenZero) {
	RateLimiter limiter({
		.max_tokens = 5,
		.refill_interval = std::chrono::milliseconds(1),
		.initial_tokens = 5,
		.daily_limit = 0,
	});

	// Should not be limited by daily counter when daily_limit is 0
	EXPECT_TRUE(limiter.try_acquire());
	EXPECT_TRUE(limiter.try_acquire());
	EXPECT_TRUE(limiter.try_acquire());

	// Regression: a disabled daily limit must report "unlimited" headroom, NOT
	// 0. CDOClient::do_get() rejects with quota_exceeded when remaining <= 0, so
	// returning 0 here would block every request whenever the cap is disabled.
	EXPECT_GT(limiter.daily_requests_remaining(), 0);
	EXPECT_EQ(limiter.daily_requests_remaining(), std::numeric_limits<std::int32_t>::max());
}

TEST(ScopedRateLimitTest, AcquiresToken) {
	RateLimiter limiter({.max_tokens = 1, .refill_interval = 1h, .initial_tokens = 1});
	{
		ScopedRateLimit scoped(limiter);
		EXPECT_TRUE(scoped.acquired());
		EXPECT_TRUE(static_cast<bool>(scoped));
	}
	EXPECT_EQ(limiter.available_tokens(), 0);
}

} // namespace
} // namespace ncei
