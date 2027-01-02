#include "photoframe/weather.h"
#include "app/json.h"
#include "photoframe/drive.h"
#include "photoframe/pfr.h"
#include "photoframe/reader.h"
#include <cmath>
#include <cstdio>

namespace pf {

static int hundredths(float degrees) { return int(std::lround(double(degrees) * 100)); }
static int16_t tenths(float degrees) { return int16_t(std::lround(double(degrees) * 10)); }
static bool same_place(float a, float b, float c, float d) { return hundredths(a) == hundredths(c) && hundredths(b) == hundredths(d); }

const char *to_string(Sky sky) {
  static constexpr const char *names[] = {"", "clear", "partly_cloudy", "cloudy", "fog", "rain", "snow", "storm"};
  return names[int(sky)];
}

bool City::operator==(const City &o) const {
  return std::strcmp(name, o.name) == 0 && same_place(latitude, longitude, o.latitude, o.longitude);
}
bool Forecast::of(const City &city) const {
  return asked && city.chosen() && same_place(latitude, longitude, city.latitude, city.longitude);
}

// ---- The forecast ----

bool write_forecast_look(const City &city, Buffer<char> &address) {
  char latitude[16], longitude[16];
  std::snprintf(latitude, sizeof(latitude), "%.2f", double(city.latitude));
  std::snprintf(longitude, sizeof(longitude), "%.2f", double(city.longitude));
  return city.chosen() &&
         write_form("https://api.open-meteo.com/v1/forecast?",
                    {{"latitude", latitude}, {"longitude", longitude},
                     {"daily", "weather_code,temperature_2m_max,temperature_2m_min,precipitation_sum,sunshine_duration,daylight_duration"},
                     {"timezone", "auto"}},
                    address);
}

// code: of the WMO, the worst of the day. One cloudy hour is enough to call the whole day cloudy, and a few drops to call it
// rainy. So rain counts from one millimetre, and without it what counts is how much sun there is.
static Sky sky_of(int code, float millimetres, float sun) {
  if (code >= 95)
    return Sky::Storm;
  const bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86, rain = code >= 51 && !snow;
  if ((snow || rain) && millimetres >= 1)
    return snow ? Sky::Snow : Sky::Rain;
  if (sun >= 0.8f)
    return Sky::Clear;
  if (sun >= 0.4f)
    return Sky::PartlyCloudy;
  return code == 45 || code == 48 ? Sky::Fog : Sky::Cloudy;
}

static bool read_day(const char *text, Date &date) {
  Date found;
  if (!text || std::sscanf(text, "%4d-%2d-%2d", &found.year, &found.month, &found.day) != 3 || found.year < 2000 || found.month < 1 ||
      found.month > 12 || found.day < 1 || found.day > 31)
    return false;
  date = found;
  return true;
}

bool read_forecast(const char *json, size_t length, Forecast &forecast) {
  JsonDocument document;
  if (deserializeJson(document, json, length))
    return false;
  const JsonVariantConst daily = document["daily"];
  const auto number = [&](const char *name, int day, float &value) {
    const JsonVariantConst found = daily[name][day];
    value = found.as<float>();
    return found.is<float>();
  };
  Forecast read = forecast;
  int known = 0;
  for (int i = 0; i < Forecast::kDays; i++) {
    Forecast::Day &day = read.days[i] = {};
    float code, water, sun, light;
    if (!read_day(daily["time"][i].as<const char *>(), day.date) || !number("weather_code", i, code) || !number("temperature_2m_max", i, day.high) ||
        !number("temperature_2m_min", i, day.low) || std::fabs(day.high) > 100 || std::fabs(day.low) > 100) {
      day = {}; // the last days may not be ready yet
      continue;
    }
    day.high = float(tenths(day.high) / 10.0), day.low = float(tenths(day.low) / 10.0); // as they are kept in the file
    number("precipitation_sum", i, water);
    number("sunshine_duration", i, sun);
    number("daylight_duration", i, light);
    day.sky = sky_of(int(code), water, light > 0 ? sun / light : 0);
    known++;
  }
  if (known)
    forecast = read;
  return known > 0;
}

Weather weather_of(const Forecast &forecast, const City &city, const Date &today, bool fahrenheit) {
  if (!forecast.of(city))
    return {};
  const auto rounded = [&](float celsius) { return int(std::lround(fahrenheit ? double(celsius) * 1.8 + 32 : double(celsius))); };
  for (const Forecast::Day &day : forecast.days)
    if (day.sky != Sky::Unknown && day.date.year == today.year && day.date.month == today.month && day.date.day == today.day)
      return {day.sky, rounded(day.high), rounded(day.low)};
  return {};
}

// ---- The city ----

bool write_city_look(const char *name, const char *language, Buffer<char> &address) {
  return *name && write_form("https://geocoding-api.open-meteo.com/v1/search?",
                             {{"name", name}, {"count", "8"}, {"language", language}, {"format", "json"}}, address);
}

bool write_cities(const char *answer, size_t length, Buffer<char> &json) {
  JsonDocument found, page;
  if (deserializeJson(found, answer, length) || !found.is<JsonObjectConst>())
    return false;
  const JsonArray cities = page.to<JsonArray>();
  for (const JsonVariantConst one : found["results"].as<JsonArrayConst>()) { // it is missing when there are none
    const char *name = one["name"], *region = one["admin1"], *country = one["country"];
    const JsonVariantConst latitude = one["latitude"], longitude = one["longitude"];
    if (!name || !*name || std::strlen(name) >= City::kMostName || !latitude.is<float>() || !longitude.is<float>())
      continue;
    char where[160];
    std::snprintf(where, sizeof(where), "%s%s%s", region ? region : "", region && country ? ", " : "", country ? country : "");
    const JsonObject city = cities.add<JsonObject>();
    city["name"] = name;
    city["where"] = where;
    city["latitude"] = hundredths(latitude.as<float>()) / 100.0;
    city["longitude"] = hundredths(longitude.as<float>()) / 100.0;
    if (const char *code = one["country_code"])
      city["country"] = code;
  }
  return write_json(page, json);
}

// ---- File ----
//
// Version, position in hundredths of a degree, when it was asked, days, CRC32 of everything before it. A day: year, month, day, sky,
// highest and lowest in tenths of a degree.
static constexpr uint8_t kVersion = 1;
static constexpr size_t kStart = 17, kDay = 9, kBytes = kStart + Forecast::kDays * kDay + 4;

template <typename T> static uint8_t *put(uint8_t *to, T value) {
  for (size_t i = 0; i < sizeof(T); i++)
    *to++ = uint8_t(uint64_t(value) >> (8 * i));
  return to;
}
template <typename T> static const uint8_t *get(const uint8_t *from, T &value) {
  uint64_t bits = 0;
  for (size_t i = 0; i < sizeof(T); i++)
    bits |= uint64_t(*from++) << (8 * i);
  value = T(bits);
  return from;
}

bool save_forecast(const char *path, const Forecast &forecast) {
  uint8_t data[kBytes];
  uint8_t *to = put(data, kVersion);
  to = put(to, int32_t(hundredths(forecast.latitude)));
  to = put(to, int32_t(hundredths(forecast.longitude)));
  to = put(to, forecast.asked);
  for (const Forecast::Day &day : forecast.days) {
    to = put(to, uint16_t(day.date.year));
    to = put(to, uint8_t(day.date.month));
    to = put(to, uint8_t(day.date.day));
    to = put(to, uint8_t(day.sky));
    to = put(to, tenths(day.high));
    to = put(to, tenths(day.low));
  }
  put(to, crc32(data, size_t(to - data)));
  char temporary[200];
  const FilePart part = {data, sizeof(data)};
  return std::snprintf(temporary, sizeof(temporary), "%s.tmp", path) < int(sizeof(temporary)) && write_file(temporary, path, &part, 1);
}

bool load_forecast(const char *path, Forecast &forecast) {
  uint8_t data[kBytes];
  FileReader file;
  uint32_t crc;
  if (file.open(path) != Status::Ok || file.size() != kBytes || file.read(data, kBytes) != kBytes || data[0] != kVersion)
    return false;
  get(data + kBytes - 4, crc);
  if (crc != crc32(data, kBytes - 4))
    return false;
  int32_t latitude, longitude;
  const uint8_t *from = get(data + 1, latitude);
  from = get(from, longitude);
  from = get(from, forecast.asked);
  forecast.latitude = float(latitude / 100.0), forecast.longitude = float(longitude / 100.0);
  for (Forecast::Day &day : forecast.days) {
    uint16_t year;
    uint8_t month, number, sky;
    int16_t high, low;
    from = get(get(get(get(get(get(from, year), month), number), sky), high), low);
    day = {{year, month, number, 0}, sky <= uint8_t(Sky::Storm) ? Sky(sky) : Sky::Unknown, float(high / 10.0), float(low / 10.0)};
  }
  return true;
}

} // namespace pf
