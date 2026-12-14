#include "ncei/csv_parser.hpp"
#include "ncei/date_range.hpp"
#include "ncei/rate_limit.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../src/url.hpp"

namespace ncei {
namespace {

class SplitMix64 {
public:
	explicit constexpr SplitMix64(std::uint64_t seed) noexcept : state_(seed) {}

	[[nodiscard]] constexpr std::uint64_t next() noexcept {
		std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
		z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
		z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
		return z ^ (z >> 31U);
	}

	[[nodiscard]] std::int32_t range_i32(std::int32_t lo, std::int32_t hi) noexcept {
		const std::uint64_t span =
			static_cast<std::uint64_t>(static_cast<std::int64_t>(hi) - lo) + 1ULL;
		return static_cast<std::int32_t>(static_cast<std::int64_t>(lo) +
										 static_cast<std::int64_t>(next() % span));
	}

	[[nodiscard]] std::size_t range_size(std::size_t lo, std::size_t hi) noexcept {
		return lo + static_cast<std::size_t>(next() % (hi - lo + 1));
	}

private:
	std::uint64_t state_;
};

bool is_leap_year(std::int32_t year) noexcept {
	return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

std::int32_t days_in_month(std::int32_t year, std::int32_t month) noexcept {
	static constexpr std::int32_t kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	if (month == 2 && is_leap_year(year)) {
		return 29;
	}
	return kDays[month - 1];
}

std::string random_valid_date(SplitMix64& rng, std::int32_t min_year, std::int32_t max_year) {
	const std::int32_t year = rng.range_i32(min_year, max_year);
	const std::int32_t month = rng.range_i32(1, 12);
	const std::int32_t day = rng.range_i32(1, days_in_month(year, month));
	return format_date({.year = year, .month = month, .day = day});
}

std::string encode_csv_field(std::string_view field, bool force_quote) {
	const bool needs_quote =
		force_quote || field.find_first_of(",\"\r\n") != std::string_view::npos;
	if (!needs_quote) {
		return std::string(field);
	}
	std::string out;
	out.reserve(field.size() + 4);
	out += '"';
	for (char c : field) {
		if (c == '"') {
			out += "\"\"";
		} else {
			out += c;
		}
	}
	out += '"';
	return out;
}

int hex_nibble(char c) noexcept {
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'A' && c <= 'F') {
		return 10 + (c - 'A');
	}
	return -1;
}

std::string percent_decode(std::string_view encoded) {
	std::string out;
	out.reserve(encoded.size());
	for (std::size_t i = 0; i < encoded.size(); ++i) {
		if (encoded[i] == '%') {
			EXPECT_LT(i + 2, encoded.size());
			const int hi = hex_nibble(encoded[i + 1]);
			const int lo = hex_nibble(encoded[i + 2]);
			EXPECT_GE(hi, 0);
			EXPECT_GE(lo, 0);
			out += static_cast<char>((hi << 4) | lo);
			i += 2;
		} else {
			out += encoded[i];
		}
	}
	return out;
}

TEST(DateRangeProperties, ParseFormatRoundTripAndLeapYears) {
	SplitMix64 rng(0x51A7C0DE12345678ULL);
	for (int i = 0; i < 1000; ++i) {
		const std::string iso = random_valid_date(rng, 1, 9999);
		const DateParts parts = parse_date(iso);
		EXPECT_EQ(format_date(parts), iso);
		EXPECT_GE(parts.month, 1);
		EXPECT_LE(parts.month, 12);
		EXPECT_GE(parts.day, 1);
		EXPECT_LE(parts.day, days_in_month(parts.year, parts.month));
	}
	for (std::int32_t century : {1700, 1800, 1900, 2100, 2200, 2300}) {
		const std::string feb29 = std::to_string(century) + "-02-29";
		EXPECT_THROW((void)parse_date(feb29), std::invalid_argument);
	}
	for (std::int32_t leap_century : {1600, 2000, 2400}) {
		const std::string feb29 = std::to_string(leap_century) + "-02-29";
		EXPECT_EQ(format_date(parse_date(feb29)), feb29);
	}
}

TEST(DateRangeProperties, AddDaysInverseAndTriangleInequality) {
	SplitMix64 rng(0xD00D1E55CAFEBABEULL);
	for (int i = 0; i < 500; ++i) {
		const std::string a = random_valid_date(rng, 1800, 2200);
		const std::string b = random_valid_date(rng, 1800, 2200);
		const std::string c = random_valid_date(rng, 1800, 2200);
		const std::int32_t delta = rng.range_i32(-20000, 20000);

		const std::string shifted = add_days(a, delta);
		EXPECT_EQ(add_days(shifted, -delta), a);
		EXPECT_EQ(days_between(a, shifted), delta);
		EXPECT_EQ(days_between(a, b), -days_between(b, a));
		EXPECT_EQ(days_between(a, b) + days_between(b, c), days_between(a, c));
	}
}

TEST(DateRangeProperties, SplitRangeContiguousAndBounded) {
	SplitMix64 rng(0xF00DCAFE99887766ULL);
	for (int i = 0; i < 300; ++i) {
		const std::string start = random_valid_date(rng, 1950, 2040);
		const std::int32_t span = rng.range_i32(0, 3000);
		const std::string end = add_days(start, span);
		const std::int32_t max_days = rng.range_i32(0, 500);

		const std::vector<DateRange> chunks = split_date_range(start, end, max_days);
		ASSERT_FALSE(chunks.empty());
		EXPECT_EQ(chunks.front().first, start);
		EXPECT_EQ(chunks.back().second, end);

		std::int64_t covered_days = 0;
		for (std::size_t idx = 0; idx < chunks.size(); ++idx) {
			const std::int32_t chunk_span = days_between(chunks[idx].first, chunks[idx].second);
			EXPECT_GE(chunk_span, 0);
			EXPECT_LE(chunk_span, max_days);
			covered_days += static_cast<std::int64_t>(chunk_span) + 1;
			if (idx + 1 < chunks.size()) {
				EXPECT_EQ(add_days(chunks[idx].second, 1), chunks[idx + 1].first);
			}
		}
		EXPECT_EQ(covered_days, static_cast<std::int64_t>(span) + 1);
	}
}

TEST(CsvParserProperties, Rfc4180RoundTripWithBomCrlfAndQuotedNewlines) {
	SplitMix64 rng(0xC57A11B042424242ULL);
	static constexpr std::string_view kAlphabet = "abcXYZ019 ,\"\n\r-_:;+";
	const DelimitedParser parser(DelimitedParser::Delimiter::Comma);

	for (int trial = 0; trial < 250; ++trial) {
		const std::size_t num_rows = rng.range_size(1, 8);
		const std::size_t num_cols = rng.range_size(2, 6);
		const bool add_bom = (rng.next() & 1ULL) != 0;
		const std::string_view eol = (rng.next() & 1ULL) != 0 ? "\r\n" : "\n";

		std::vector<std::vector<std::string>> expected(num_rows);
		std::string csv;
		if (add_bom) {
			csv.append("\xEF\xBB\xBF", 3);
		}
		for (std::size_t r = 0; r < num_rows; ++r) {
			expected[r].resize(num_cols);
			for (std::size_t c = 0; c < num_cols; ++c) {
				const std::size_t len = rng.range_size(0, 12);
				std::string cell;
				cell.reserve(len);
				for (std::size_t k = 0; k < len; ++k) {
					cell += kAlphabet[rng.range_size(0, kAlphabet.size() - 1)];
				}
				expected[r][c] = cell;
				if (c != 0) {
					csv += ',';
				}
				csv += encode_csv_field(cell, (rng.next() & 3ULL) == 0);
			}
			csv += eol;
		}

		const std::vector<std::vector<std::string>> parsed = parser.parse(csv);
		ASSERT_EQ(parsed.size(), expected.size()) << "trial " << trial;
		for (std::size_t r = 0; r < num_rows; ++r) {
			EXPECT_EQ(parsed[r], expected[r]) << "trial " << trial << " row " << r;
		}
		EXPECT_EQ(parser.parse_header(csv), expected.front()) << "trial " << trial;
	}
}

TEST(UrlEncodingProperties, BijectiveEncodeDecodeAndAlphabet) {
	SplitMix64 rng(0x0987654321ABCDEFULL);
	for (int trial = 0; trial < 500; ++trial) {
		const std::size_t len = rng.range_size(0, 64);
		std::string raw;
		raw.reserve(len);
		for (std::size_t i = 0; i < len; ++i) {
			raw += static_cast<char>(rng.next() & 0xFFULL);
		}
		const std::string encoded = detail::encode(raw);
		for (std::size_t i = 0; i < encoded.size(); ++i) {
			const unsigned char c = static_cast<unsigned char>(encoded[i]);
			if (c == '%') {
				ASSERT_LT(i + 2, encoded.size());
				EXPECT_GE(hex_nibble(encoded[i + 1]), 0);
				EXPECT_GE(hex_nibble(encoded[i + 2]), 0);
				i += 2;
			} else {
				const bool unreserved = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
										(c >= '0' && c <= '9') || c == '-' || c == '_' ||
										c == '.' || c == '~';
				EXPECT_TRUE(unreserved);
			}
		}
		EXPECT_EQ(percent_decode(encoded), raw);
	}
}

TEST(UrlEncodingProperties, CsvSeparatorsRemainLiteral) {
	SplitMix64 rng(0xABCDEF0123456789ULL);
	static constexpr std::string_view kChars = "ab09,=+-&/%? :~_.";
	for (int trial = 0; trial < 300; ++trial) {
		const std::size_t count = rng.range_size(1, 8);
		std::vector<std::string> items(count);
		for (std::size_t i = 0; i < count; ++i) {
			const std::size_t len = rng.range_size(0, 10);
			for (std::size_t k = 0; k < len; ++k) {
				items[i] += kChars[rng.range_size(0, kChars.size() - 1)];
			}
		}
		const std::string joined = detail::encode_csv(items);
		const std::size_t commas =
			static_cast<std::size_t>(std::count(joined.begin(), joined.end(), ','));
		EXPECT_EQ(commas, count - 1);

		std::vector<std::string> decoded;
		std::size_t pos = 0;
		while (true) {
			const std::size_t comma = joined.find(',', pos);
			if (comma == std::string::npos) {
				decoded.push_back(percent_decode(std::string_view(joined).substr(pos)));
				break;
			}
			decoded.push_back(percent_decode(std::string_view(joined).substr(pos, comma - pos)));
			pos = comma + 1;
		}
		EXPECT_EQ(decoded, items);
	}
}

TEST(RateLimiterProperties, DualBudgetConservationAndImmediateQuotaFail) {
	SplitMix64 rng(0x1122334455667788ULL);
	for (int trial = 0; trial < 200; ++trial) {
		const std::uint16_t max_tokens = static_cast<std::uint16_t>(rng.range_i32(1, 12));
		const std::uint16_t init_tokens =
			static_cast<std::uint16_t>(rng.range_i32(0, static_cast<std::int32_t>(max_tokens) + 3));
		const std::int32_t daily_limit = rng.range_i32(-1, 15);

		RateLimiter limiter({
			.max_tokens = max_tokens,
			.refill_interval = std::chrono::milliseconds(60000),
			.initial_tokens = init_tokens,
			.daily_limit = daily_limit,
		});

		const std::uint16_t effective_init = std::min(init_tokens, max_tokens);
		std::int32_t acquired = 0;
		const int steps = rng.range_i32(1, 25);
		for (int s = 0; s < steps; ++s) {
			if (limiter.try_acquire()) {
				++acquired;
			}
			EXPECT_LE(limiter.available_tokens(), max_tokens);
			if (daily_limit > 0) {
				EXPECT_EQ(limiter.daily_requests_remaining(), daily_limit - acquired);
				EXPECT_LE(acquired, daily_limit);
				EXPECT_GE(limiter.daily_requests_remaining(), 0);
			} else {
				EXPECT_EQ(limiter.daily_requests_remaining(),
						  std::numeric_limits<std::int32_t>::max());
			}
		}

		const std::int32_t expected_max =
			daily_limit > 0 ? std::min<std::int32_t>(effective_init, daily_limit) : effective_init;
		EXPECT_EQ(acquired, std::min<std::int32_t>(steps, expected_max));

		if (daily_limit > 0 && limiter.daily_requests_remaining() == 0) {
			// Exhausted daily quota must fail fast without sleeping until max_wait or UTC midnight.
			const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
			EXPECT_FALSE(limiter.acquire());
			EXPECT_FALSE(limiter.acquire_for(std::chrono::milliseconds(500)));
			const std::chrono::milliseconds elapsed =
				std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - t0);
			EXPECT_LT(elapsed.count(), 100);
		}
	}
}

TEST(RateLimiterProperties, ConcurrentAcquisitionAccounting) {
	constexpr std::int32_t kDailyLimit = 25;
	constexpr std::uint16_t kMaxTokens = 40;
	RateLimiter limiter({
		.max_tokens = kMaxTokens,
		.refill_interval = std::chrono::milliseconds(60000),
		.initial_tokens = kMaxTokens,
		.daily_limit = kDailyLimit,
	});

	std::atomic<std::int32_t> successes{0};
	std::vector<std::thread> workers;
	workers.reserve(8);
	for (int t = 0; t < 8; ++t) {
		workers.emplace_back([&]() {
			for (int i = 0; i < 10; ++i) {
				if (limiter.try_acquire()) {
					successes.fetch_add(1, std::memory_order_relaxed);
				}
			}
		});
	}
	for (std::thread& worker : workers) {
		worker.join();
	}

	EXPECT_EQ(successes.load(), kDailyLimit);
	EXPECT_EQ(limiter.daily_requests_remaining(), 0);
	EXPECT_EQ(limiter.available_tokens(), kMaxTokens - kDailyLimit);
}

} // namespace
} // namespace ncei
