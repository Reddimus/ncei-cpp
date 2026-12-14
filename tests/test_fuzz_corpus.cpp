#include <algorithm>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "fuzz/fuzz_inputs.hpp"

namespace ncei {
namespace {

std::vector<std::filesystem::path> corpus_files(std::string_view subdir) {
	const std::filesystem::path dir = std::filesystem::path(NCEI_FUZZ_CORPUS_DIR) / subdir;
	std::vector<std::filesystem::path> files;
	if (!std::filesystem::exists(dir)) {
		return files;
	}
	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(dir)) {
		if (entry.is_regular_file()) {
			files.push_back(entry.path());
		}
	}
	std::sort(files.begin(), files.end());
	return files;
}

template <typename Fn>
void replay_exact_buffers(std::string_view subdir, Fn&& fn) {
	const std::vector<std::filesystem::path> files = corpus_files(subdir);
	ASSERT_FALSE(files.empty()) << "Missing corpus seeds for " << subdir;
	for (const std::filesystem::path& path : files) {
		std::ifstream stream(path, std::ios::binary | std::ios::ate);
		ASSERT_TRUE(stream.is_open()) << path.string();
		const std::streamsize raw_size = stream.tellg();
		ASSERT_GE(raw_size, 0) << path.string();
		stream.seekg(0, std::ios::beg);
		const std::size_t size = static_cast<std::size_t>(raw_size);
		// Exact-sized heap allocation without NUL terminator trips ASan redzones on 1-byte
		// overread.
		std::unique_ptr<char[]> buffer = std::make_unique<char[]>(size);
		if (size > 0) {
			ASSERT_TRUE(stream.read(buffer.get(), raw_size)) << path.string();
		}
		fn(std::string_view(buffer.get(), size));
	}
}

TEST(FuzzCorpusReplay, CdoJsonSeedsExactBuffers) {
	replay_exact_buffers("fuzz_cdo_json", fuzz::fuzz_cdo_json);
}

TEST(FuzzCorpusReplay, DataServiceSeedsExactBuffers) {
	replay_exact_buffers("fuzz_data_service", fuzz::fuzz_data_service);
}

TEST(FuzzCorpusReplay, MonitoringSeedsExactBuffers) {
	replay_exact_buffers("fuzz_monitoring", fuzz::fuzz_monitoring);
}

TEST(FuzzCorpusReplay, DateAndUrlSeedsExactBuffers) {
	replay_exact_buffers("fuzz_date_url", fuzz::fuzz_date_url);
}

} // namespace
} // namespace ncei
