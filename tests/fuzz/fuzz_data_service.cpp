#include <cstddef>
#include <cstdint>
#include <string_view>

#include "fuzz_inputs.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	ncei::fuzz::fuzz_data_service(std::string_view(reinterpret_cast<const char*>(data), size));
	return 0;
}
