#include "network/weather.h"
#include "board/clock.h"
#include "network/https.h"
#include "storage/internal.h"
#include <Arduino.h>
#include <ctime>
#include <unistd.h>
#include <utility>

using namespace pf;

namespace weather {

static Forecast known;
static bool loaded = false;
RTC_DATA_ATTR static time_t failed_at = 0;

static const Forecast &forecast() {
  if (!std::exchange(loaded, true))
    load_forecast(internal::kWeather, known);
  return known;
}

Weather today(const Settings &settings) {
  StatusBar now;
  board_clock::tell(now);
  return weather_of(forecast(), settings.city, now.date, settings.fahrenheit);
}

bool due(const Settings &settings, uint32_t seconds) {
  constexpr time_t kPause = 3600;
  const time_t now = time(nullptr);
  if (settings.bar != Bar::Day || !settings.city.chosen() || (now >= failed_at && now - failed_at < kPause))
    return false;
  const int64_t age = int64_t(now) - forecast().asked;
  return !forecast().of(settings.city) || age < 0 || age > int64_t(seconds);
}

bool fetch(const City &city) {
  Buffer<char> address, answer;
  size_t length = 0;
  Forecast fresh;
  if (!board_clock::known() || !write_forecast_look(city, address))
    return false;
  failed_at = time(nullptr); // until it has arrived
  {
    std::lock_guard working(https::busy());
    if (https::ask({.who = "weather", .what = "forecast", .url = address.data()}, answer, length) != 200)
      return false;
  }
  if (!read_forecast(answer.data(), length, fresh))
    return false;
  fresh.latitude = city.latitude, fresh.longitude = city.longitude, fresh.asked = time(nullptr);
  failed_at = 0;
  loaded = true;
  known = fresh;
  if (!save_forecast(internal::kWeather, known))
    Serial.println("the forecast was NOT saved");
  return true;
}

void forget() {
  known = {};
  loaded = true;
  failed_at = 0;
  unlink(internal::kWeather);
}

DriveAnswer find(const char *name, const char *language, Buffer<char> &json) {
  Buffer<char> address, answer;
  size_t length = 0;
  if (!write_city_look(name, language, address))
    return DriveAnswer::Refused;
  std::lock_guard working(https::busy());
  const DriveAnswer result = drive_answer(https::ask({.who = "weather", .what = "city", .url = address.data(), .most = 32 * 1024}, answer, length));
  return result != DriveAnswer::Ok || write_cities(answer.data(), length, json) ? result : DriveAnswer::Unreachable;
}

} // namespace weather
