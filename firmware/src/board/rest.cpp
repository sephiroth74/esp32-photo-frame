#include "board/rest.h"
#include "hardware.h"
#include "board/power.h"
#include <Arduino.h>
#include <Preferences.h>
#include <algorithm>
#include <driver/rtc_io.h>
#include <esp_rtc_time.h>
#include <esp_sleep.h>

namespace rest {

constexpr gpio_num_t kButton = gpio_num_t(PIN_BUTTON);
constexpr uint64_t kSecond = 1000000;

// This memory stays on during sleep, and goes back to these values at any other start.
RTC_DATA_ATTR static uint64_t slept_at = 0, wake_at = 0; // microseconds of the clock that never stops; 0 = until the button
RTC_DATA_ATTR static bool was_stuck = false;
RTC_DATA_ATTR static Report counts;

static Wake reason() {
  switch (esp_reset_reason()) {
  case ESP_RST_DEEPSLEEP:
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0)
      return was_stuck ? Wake::Released : Wake::Button;
    return Wake::Timer;
  case ESP_RST_PANIC:
  case ESP_RST_INT_WDT:
  case ESP_RST_TASK_WDT:
  case ESP_RST_WDT:
  case ESP_RST_BROWNOUT:
  case ESP_RST_PWR_GLITCH:
  case ESP_RST_CPU_LOCKUP: return Wake::Fault;
  case ESP_RST_SW:
  case ESP_RST_USB:
  case ESP_RST_JTAG: return Wake::Restart;
  default: return Wake::PowerOn;
  }
}

Wake wake() {
  static bool known = false;
  static Wake result;
  if (known)
    return result;
  known = true;
  result = reason();
  rtc_gpio_deinit(kButton);
  pinMode(kButton, INPUT_PULLUP);
  power::wake();
  if (result == Wake::Fault) {
    Preferences memory;
    memory.begin("faults");
    memory.putUInt("count", memory.getUInt("count") + 1);
  }
  if (result >= Wake::Timer) {
    (result == Wake::Timer ? counts.by_itself : counts.by_button)++;
    counts.last_seconds = uint32_t((esp_rtc_get_time_us() - slept_at) / kSecond);
  }
  return result;
}

bool button_stuck() { return wake() == Wake::Timer && was_stuck && digitalRead(kButton) == LOW; }

const Report &report() { return counts; }

const char *name(Wake wake) {
  static const char *const names[] = {"power on", "restart", "FAULT", "timer", "button", "button released"};
  return names[int(wake)];
}

const char *why() {
  switch (wake()) {
  case Wake::PowerOn: return "power";
  case Wake::Restart: return "restart";
  case Wake::Timer: return "timer";
  case Wake::Button:
  case Wake::Released: return "button";
  case Wake::Fault: break;
  }
  const esp_reset_reason_t reason = esp_reset_reason();
  return reason == ESP_RST_BROWNOUT || reason == ESP_RST_PWR_GLITCH ? "voltage" : reason == ESP_RST_PANIC ? "crash" : "hang";
}

uint32_t faults() {
  Preferences memory;
  return memory.begin("faults") ? memory.getUInt("count") : 0;
}

void start(uint32_t seconds, bool unchanged, bool stuck) {
  const uint64_t now = esp_rtc_get_time_us();
  uint64_t until = seconds ? now + seconds * kSecond : 0;
  if (unchanged && until && wake_at && wake() != Wake::Timer) // the timer has already had its turn
    until = std::min(until, std::max(wake_at, now + kSecond));
  slept_at = now;
  wake_at = until;
  was_stuck = stuck;
  counts.last_wanted = until ? uint32_t((until - now) / kSecond) : 0;

  power::sleep();
  rtc_gpio_init(kButton);
  rtc_gpio_set_direction(kButton, RTC_GPIO_MODE_INPUT_ONLY);
  rtc_gpio_pulldown_dis(kButton);
  rtc_gpio_pullup_en(kButton);
  delay(1); // the pull-up needs a moment
  esp_sleep_enable_ext0_wakeup(kButton, stuck ? 1 : 0);
  if (until)
    esp_sleep_enable_timer_wakeup(until - now);
  Serial.flush();
  esp_deep_sleep_start();
}

} // namespace rest
