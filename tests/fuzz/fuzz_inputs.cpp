#include "fuzz_inputs.hpp"

#include "ncei/csv_parser.hpp"
#include "ncei/date_range.hpp"
#include "ncei/error.hpp"
#include "ncei/models/climate_index.hpp"
#include "ncei/models/common.hpp"
#include "ncei/models/data_service/data_point.hpp"
#include "ncei/pagination.hpp"
#include "ncei/retry.hpp"

#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/url.hpp"

namespace ncei::fuzz {

namespace {

bool is_upper_hex(char c) noexcept {
	return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}

bool is_unreserved(unsigned char c) noexcept {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
		   c == '_' || c == '.' || c == '~';
}

void assert_valid_encoded(std::string_view encoded, bool allow_comma) noexcept {
	for (std::size_t i = 0; i < encoded.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(encoded[i]);
		if (c == '%') {
			if (i + 2 >= encoded.size() || !is_upper_hex(encoded[i + 1]) ||
				!is_upper_hex(encoded[i + 2])) {
				std::abort();
			}
			i += 2;
		} else if (!is_unreserved(c) && !(allow_comma && c == ',')) {
			std::abort();
		}
	}
}

} // namespace

void fuzz_cdo_json(std::string_view input) {
	{
		CDOResponse<Dataset> resp;
		if (deserialize_cdo_list(input, resp)) {
			(void)resp.has_more();
			(void)resp.next_offset();
		}
	}
	{
		CDOResponse<CDOStation> resp;
		if (deserialize_cdo_list(input, resp)) {
			(void)resp.has_more();
			(void)resp.next_offset();
		}
	}
	{
		CDOResponse<DataRecord> resp;
		if (deserialize_cdo_list(input, resp)) {
			(void)resp.has_more();
			(void)resp.next_offset();
		}
	}
	{
		CDOResponse<DataType> resp;
		(void)deserialize_cdo_list(input, resp);
	}
	{
		CDOResponse<Location> resp;
		(void)deserialize_cdo_list(input, resp);
	}
	{
		CDOResponse<DataCategory> resp;
		(void)deserialize_cdo_list(input, resp);
	}
	{
		CDOResponse<LocationCategory> resp;
		(void)deserialize_cdo_list(input, resp);
	}
	{
		Dataset ds;
		(void)deserialize_dataset(input, ds);
		CDOStation station;
		(void)deserialize_station(input, station);
		DataRecord rec;
		(void)deserialize_data_record(input, rec);
	}
	{
		const std::string body(input);
		(void)Error::from_response(400, body);
		(void)Error::from_response(429, body);
		(void)Error::from_response(500, body);
		(void)parse_retry_after(input);
	}
}

void fuzz_data_service(std::string_view input) {
	{
		DataPointCollection dpc;
		if (deserialize_data_point_collection(input, dpc)) {
			for (const DataPoint& pt : dpc.records) {
				(void)pt.get("TMAX");
				(void)pt.get_double("TMAX");
			}
		}
	}
	{
		DatasetMetadata meta;
		(void)deserialize_dataset_metadata(input, meta);
	}
	{
		DataSearchResult single;
		(void)deserialize_data_search_result(input, single);
		std::vector<DataSearchResult> many;
		(void)deserialize_data_search_results(input, many);
		DatasetSearchResult ds_res;
		(void)deserialize_dataset_search_result(input, ds_res);
	}
	{
		const DelimitedParser csv(DelimitedParser::Delimiter::Comma);
		(void)csv.parse(input);
		(void)csv.parse_header(input);
		(void)csv.parse_line(input);

		const DelimitedParser ssv(DelimitedParser::Delimiter::Space);
		(void)ssv.parse(input);
		(void)ssv.parse_line(input);

		const DataPointCollection parsed_csv = parse_csv_data(input);
		for (const DataPoint& pt : parsed_csv.records) {
			(void)pt.get_double("TMAX");
		}
		(void)parse_ssv_data(input);
	}
}

void fuzz_monitoring(std::string_view input) {
	CagSeries cag;
	(void)deserialize_cag_series(input, cag);

	GistempSeries gistemp;
	(void)deserialize_gistemp_csv(input, gistemp);

	SeaIceSeries monthly_ice;
	(void)deserialize_nsidc_sea_ice_csv(input, true, monthly_ice);

	SeaIceSeries daily_ice;
	(void)deserialize_nsidc_sea_ice_csv(input, false, daily_ice);
}

void fuzz_date_url(std::string_view input) {
	const std::string encoded = detail::encode(input);
	assert_valid_encoded(encoded, false);

	const std::string encoded_csv = detail::encode_csv_string(input);
	assert_valid_encoded(encoded_csv, true);

	std::size_t split = input.find('|');
	if (split == std::string_view::npos) {
		split = input.find('\n');
	}
	const std::string first(split == std::string_view::npos ? input : input.substr(0, split));
	const std::string second(split == std::string_view::npos ? input : input.substr(split + 1));

	const std::int32_t max_days =
		input.empty() ? 365 : static_cast<std::int32_t>(static_cast<unsigned char>(input.back()));
	const std::int32_t delta =
		input.empty() ? 0 : static_cast<std::int32_t>(static_cast<signed char>(input.front())) * 10;

	try {
		const DateParts parts = parse_date(first);
		const std::string roundtrip = format_date(parts);
		if (roundtrip != first) {
			std::abort();
		}
		(void)add_days(first, delta);
	} catch (const std::invalid_argument&) {
	} catch (const std::out_of_range&) {
	}

	try {
		const std::int32_t diff = days_between(first, second);
		(void)date_range_exceeds(first, second, max_days);
		const std::int64_t step = static_cast<std::int64_t>(max_days) + 1;
		if (diff >= 0 && step > 0 && diff / step <= 512) {
			const std::vector<DateRange> chunks = split_date_range(first, second, max_days);
			if (chunks.empty() || chunks.front().first != first || chunks.back().second != second) {
				std::abort();
			}
		}
	} catch (const std::invalid_argument&) {
	} catch (const std::out_of_range&) {
	}
}

} // namespace ncei::fuzz
