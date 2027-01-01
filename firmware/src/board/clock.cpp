#include "board/clock.h"
#include <Arduino.h>
#include <esp_sntp.h>
#include <sys/time.h>

namespace board_clock {

constexpr time_t kOldest = 1767225600; // 1 January 2026: an earlier date means that nobody has set the clock
constexpr time_t kDay = 24 * 3600;
RTC_DATA_ATTR static time_t corrected_at = 0;

static void corrected(timeval *now) { corrected_at = now->tv_sec; }

void start(const char *time_zone) {
  setenv("TZ", *time_zone ? time_zone : "UTC0", 1);
  tzset();
}

bool known() { return time(nullptr) >= kOldest; }
bool stale() { return !known() || time(nullptr) - corrected_at > kDay || time(nullptr) < corrected_at; }

void set(int64_t unix_time) {
  if (unix_time < kOldest)
    return;
  timeval now = {.tv_sec = time_t(unix_time), .tv_usec = 0};
  settimeofday(&now, nullptr);
  corrected(&now);
}

void doubt() { corrected_at = 0; }

void ask_internet() {
  if (esp_sntp_enabled())
    esp_sntp_stop();
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_set_time_sync_notification_cb(corrected);
  esp_sntp_init();
}

static bool local(tm &out, uint32_t from_now_s = 0) {
  const time_t at = time(nullptr) + from_now_s;
  return known() && localtime_r(&at, &out);
}

int minute_of_day(uint32_t from_now_s) {
  tm at;
  return local(at, from_now_s) ? at.tm_hour * 60 + at.tm_min : -1;
}

void tell(pf::StatusBar &status) {
  tm at;
  if (!local(at))
    return;
  status.date = {at.tm_year + 1900, at.tm_mon + 1, at.tm_mday, at.tm_wday};
  status.hour = at.tm_hour;
  status.minute = at.tm_min;
}

} // namespace board_clock
