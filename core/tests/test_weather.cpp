// The weather: requests to Open-Meteo, answers, and the file with the forecast.
#include "photoframe/weather.h"
#include "test_util.h"
#include <unistd.h>

using namespace pf;

static const char kFile[] = "test_weather.bin";

static City city(const char *name, float latitude, float longitude) {
  City c;
  std::strcpy(c.name, name);
  c.latitude = latitude, c.longitude = longitude;
  return c;
}
static const City kRome = city("Roma", 41.89f, 12.51f);

// As Open-Meteo answers, with what the tests do not need.
static std::string answer(const std::string &codes, const std::string &rain, const std::string &sun) {
  return R"({"latitude":41.895107,"longitude":12.526347,"timezone":"Europe/Rome","daily_units":{"time":"iso8601","weather_code":"wmo code"},)"
         R"("daily":{"time":["2027-01-02","2027-01-03","2027-01-04","2027-01-05","2027-01-06","2027-01-07","2027-01-08"],)"
         R"("weather_code":[)" + codes + R"(],"temperature_2m_max":[14.1,13.5,9.8,9.8,-0.4,11.1,15.3],"temperature_2m_min":[10.9,4.1,3.3,2.8,-1.6,-1.2,7.5],)"
         R"("precipitation_sum":[)" + rain + R"(],"sunshine_duration":[)" + sun +
         R"(],"daylight_duration":[30000,30000,30000,30000,30000,30000,30000]}})";
}
static bool read(const std::string &json, Forecast &forecast) { return read_forecast(json.data(), json.size(), forecast); }

static void test_requests() {
  Buffer<char> address;
  CHECK(write_forecast_look(kRome, address));
  CHECK_MSG(std::string(address.data()) == "https://api.open-meteo.com/v1/forecast?latitude=41.89&longitude=12.51&daily=weather_code%2Ctemperature_2m_max"
                                           "%2Ctemperature_2m_min%2Cprecipitation_sum%2Csunshine_duration%2Cdaylight_duration&timezone=auto", "%s", address.data());
  CHECK(write_forecast_look(city("Quito", -0.18f, -78.5f), address) && std::strstr(address.data(), "latitude=-0.18&longitude=-78.50&"));
  CHECK(!write_forecast_look({}, address));
  CHECK(write_city_look("Forlì & Cesena", "it", address));
  CHECK_MSG(std::string(address.data()) == "https://geocoding-api.open-meteo.com/v1/search?name=Forl%C3%AC%20%26%20Cesena&count=8&language=it&format=json",
            "%s", address.data());
  CHECK(!write_city_look("", "it", address));
}

static void test_forecast() {
  Forecast f;
  f.latitude = 41.89f, f.longitude = 12.51f, f.asked = 1767350000;
  CHECK(read(answer("80,80,3,3,71,3,95", "26.3,0.4,0,0,3,0,0.2", "0,27000,27000,15000,0,2000,27000"), f));
  const Sky expected[] = {Sky::Rain, Sky::Clear, Sky::Clear, Sky::PartlyCloudy, Sky::Snow, Sky::Cloudy, Sky::Storm};
  for (int i = 0; i < Forecast::kDays; i++)
    CHECK_MSG(f.days[i].sky == expected[i] && (f.days[i].date == Date{2027, 1, 2 + i, 0}), "day %d: %s", i, to_string(f.days[i].sky));

  CHECK((weather_of(f, kRome, {2027, 1, 2, 6}, false) == Weather{Sky::Rain, 14, 11}));
  CHECK((weather_of(f, kRome, {2027, 1, 6, 3}, false) == Weather{Sky::Snow, 0, -2}));
  CHECK((weather_of(f, kRome, {2027, 1, 2, 6}, true) == Weather{Sky::Rain, 57, 52}));
  CHECK(weather_of(f, kRome, {2027, 1, 9, 6}, false).sky == Sky::Unknown); // too old
  CHECK(weather_of(f, kRome, {}, false).sky == Sky::Unknown);              // the day is not known
  CHECK(weather_of(f, city("Milano", 45.46f, 9.19f), {2027, 1, 2, 6}, false).sky == Sky::Unknown);
  CHECK(weather_of(f, city("Rome", 41.8903f, 12.5102f), {2027, 1, 2, 6}, false).sky == Sky::Rain); // the same place
  CHECK(weather_of(f, {}, {2027, 1, 2, 6}, false).sky == Sky::Unknown);
  CHECK(weather_of({}, city("Null Island", 0, 0), {2027, 1, 2, 6}, false).sky == Sky::Unknown);

  // Fog that clears up, and fog that stays. Drops, drizzle, showers, snow showers.
  CHECK(read(answer("45,48,51,65,82,86,77", "0,0,0.9,1,8,2,0.5", "24000,3000,12000,0,24000,0,0"), f));
  const Sky others[] = {Sky::Clear, Sky::Fog, Sky::PartlyCloudy, Sky::Rain, Sky::Rain, Sky::Snow, Sky::Cloudy};
  for (int i = 0; i < Forecast::kDays; i++)
    CHECK_MSG(f.days[i].sky == others[i], "day %d: %s", i, to_string(f.days[i].sky));

  // Days that are not ready, or that make no sense, are left out; the others stay.
  CHECK(read(answer("80,null,3,3,71,3,\"95\"", "26.3,0.4,0,0,3,0,0.2", "0,27000,27000,15000,0,2000,27000"), f));
  CHECK(f.days[0].sky == Sky::Rain && f.days[1].sky == Sky::Unknown && f.days[2].sky == Sky::Clear && f.days[6].sky == Sky::Unknown);
  CHECK(weather_of(f, kRome, {2027, 1, 3, 0}, false).sky == Sky::Unknown);
  const Forecast before = f;
  for (const char *bad : {"", "{", "[]", "null", "{}", R"({"error":true,"reason":"Latitude must be in range"})", R"({"daily":{}})", R"({"daily":{"time":["x"]}})",
                          R"({"daily":{"time":["2027-13-02"],"weather_code":[1],"temperature_2m_max":[1],"temperature_2m_min":[1]}})",
                          R"({"daily":{"time":["2027-01-02"],"weather_code":[1],"temperature_2m_max":[1e30],"temperature_2m_min":[1]}})"})
    CHECK_MSG(!read(bad, f) && f == before, "%s", bad);
  const std::string whole = answer("80,80,3,3,71,3,95", "1,1,1,1,1,1,1", "1,1,1,1,1,1,1");
  for (size_t length = 0; length < whole.size(); length++)
    CHECK(!read(whole.substr(0, length), f) && f == before);
}

static void test_cities() {
  Buffer<char> json;
  const std::string found =
      R"({"results":[{"id":3169070,"name":"Roma","latitude":41.89193,"longitude":12.51133,"country_code":"IT","country":"Italia","admin1":"Lazio"},)"
      R"({"name":"Romania","latitude":46.0,"longitude":25.0,"country":"Romania"},{"name":"Nowhere","longitude":25.0},)"
      R"({"name":"Atlantis \"west\"","latitude":-0.5,"longitude":-30.129}],"generationtime_ms":0.5})";
  CHECK(write_cities(found.data(), found.size(), json));
  CHECK_MSG(std::string(json.data()) == R"([{"name":"Roma","where":"Lazio, Italia","latitude":41.89,"longitude":12.51,"country":"IT"},)"
                                        R"({"name":"Romania","where":"Romania","latitude":46,"longitude":25},)"
                                        R"({"name":"Atlantis \"west\"","where":"","latitude":-0.5,"longitude":-30.13}])", "%s", json.data());
  const std::string none = R"({"generationtime_ms":0.3})";
  CHECK(write_cities(none.data(), none.size(), json) && std::string(json.data()) == "[]");
  CHECK(!write_cities("<html>", 6, json) && !write_cities("[]", 2, json));
}

static void test_file() {
  unlink(kFile);
  Forecast f, read_back;
  f.latitude = -33.87f, f.longitude = 151.21f, f.asked = 1767350000;
  CHECK(read(answer("80,80,3,3,71,3,95", "26.3,0.4,0,0,3,0,0.2", "0,27000,27000,15000,0,2000,27000"), f));
  CHECK(!load_forecast(kFile, read_back) && read_back == Forecast{});
  CHECK(save_forecast(kFile, f) && load_forecast(kFile, read_back) && read_back == f);
  CHECK(save_forecast(kFile, {}) && load_forecast(kFile, read_back) && read_back == Forecast{}); // the second replaces the first
  CHECK(save_forecast(kFile, f) && !save_forecast("no such folder/weather.bin", f));
  const std::vector<uint8_t> good = read_file(kFile);
  const auto write = [](const std::vector<uint8_t> &data) {
    FILE *file = std::fopen(kFile, "wb");
    std::fwrite(data.data(), 1, data.size(), file);
    std::fclose(file);
  };
  for (size_t i = 0; i < good.size(); i++) {
    std::vector<uint8_t> bad = good;
    bad[i] ^= 0x10;
    write(bad);
    CHECK(!load_forecast(kFile, read_back));
    write({good.begin(), good.begin() + long(i)});
    CHECK(!load_forecast(kFile, read_back));
  }
  CHECK(read_back == Forecast{});
  unlink(kFile);
}

int main() {
  test_requests();
  test_forecast();
  test_cities();
  test_file();
  return test_result();
}
