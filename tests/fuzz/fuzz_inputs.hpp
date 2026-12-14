#pragma once

#include <string_view>

namespace ncei::fuzz {

void fuzz_cdo_json(std::string_view input);
void fuzz_data_service(std::string_view input);
void fuzz_monitoring(std::string_view input);
void fuzz_date_url(std::string_view input);

} // namespace ncei::fuzz
