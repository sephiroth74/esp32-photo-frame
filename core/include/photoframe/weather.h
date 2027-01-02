// The weather of the bar with the day: what the frame asks Open-Meteo (open-meteo.com), and what it keeps of the answers. Nothing
// here uses the network: that is firmware/src/network/weather.cpp.
//
// The bar says how the whole day will be, not the temperature of the moment: the display may stay the same for hours.
#pragma once
#include "photoframe/base.h"

namespace pf {

enum class Sky : uint8_t { Unknown, Clear, PartlyCloudy, Cloudy, Fog, Rain, Snow, Storm };
const char *to_string(Sky sky); // "partly_cloudy". Empty = Unknown

// Of one day, as it is written on the display. The degrees are in the unit that people chose.
struct Weather {
  Sky sky = Sky::Unknown; // Unknown = nothing is written
  int high = 0, low = 0;
  bool operator==(const Weather &) const = default;
};

// Where the frame is. The position is rounded to two decimals, about a kilometre: the weather is the same.
struct City {
  static constexpr size_t kMostName = 64;
  char name[kMostName] = ""; // empty = not chosen
  float latitude = 0, longitude = 0;
  bool chosen() const { return *name; }
  bool operator==(const City &o) const;
};

struct Forecast {
  static constexpr int kDays = 7;
  struct Day {
    Date date; // without the weekday
    Sky sky = Sky::Unknown;
    float high = 0, low = 0; // Celsius
    bool operator==(const Day &) const = default;
  };
  float latitude = 0, longitude = 0; // where
  int64_t asked = 0;                 // when, in seconds since 1970; 0 = never
  Day days[kDays];
  bool of(const City &city) const;
  bool operator==(const Forecast &) const = default;
};

// ---- Requests and answers ----

bool write_forecast_look(const City &city, Buffer<char> &address);
// Only the days change. false if it is not a forecast.
bool read_forecast(const char *json, size_t length, Forecast &forecast);
// Unknown if the forecast is of another city, or too old to have today.
Weather weather_of(const Forecast &forecast, const City &city, const Date &today, bool fahrenheit);

// language: of the names, "it". false if there is nothing to look for.
bool write_city_look(const char *name, const char *language, Buffer<char> &address);
// From the answer to the one for the page: [{"name":"Rome","where":"Lazio, Italy","latitude":41.89,"longitude":12.51,"country":"IT"}]
bool write_cities(const char *answer, size_t length, Buffer<char> &json);

// ---- File ----

bool save_forecast(const char *path, const Forecast &forecast);
bool load_forecast(const char *path, Forecast &forecast); // false if it is missing or damaged: nothing changes

} // namespace pf
