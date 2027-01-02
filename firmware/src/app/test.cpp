#include "app/test.h"
#if PF_CONSOLE
#include "board/battery.h"
#include "board/clock.h"
#include "board/console.h"
#include "board/controls.h"
#include "board/features.h"
#include "board/rest.h"
#include "network/radio.h"
#include "storage/card.h"
#include "storage/internal.h"
#include <Arduino.h>
#include <algorithm>

using namespace pf;

namespace test {

// They stay during sleep.
RTC_DATA_ATTR static uint32_t every = 0;
RTC_DATA_ATTR static int8_t forced_usb = -1, forced_percent = -1;
RTC_DATA_ATTR static uint32_t forced_wakes = 0;
RTC_DATA_ATTR static bool no_home = false;
static bool crash = false;

static void apply_every(Settings &settings) {
  if (every)
    settings.timing.interval_s = every;
}

void start(Settings &settings) {
  apply_every(settings);
  if (forced_wakes && --forced_wakes == 0)
    forced_percent = -1;
}

Charge battery(const Charge &real) { return forced_percent < 0 ? real : Charge{forced_percent, 3600}; }

uint32_t sleep(uint32_t seconds) { return every && seconds ? std::min(seconds, every) : seconds; }

void home(JoinRequest &real) {
  if (no_home)
    strlcpy(real.network, "no such network", sizeof(real.network));
}

bool usb(bool real) { return forced_usb < 0 ? real : forced_usb != 0; }

Library::Convert convert(Library::Convert real) {
  return crash ? [](Reader &, const Panel &, const RenderOptions &, Frame &) -> Status { abort(); } : real;
}

static void print_status(const Flow &flow, uint32_t now_s) {
  static const char *const screens[] = {"unknown", "welcome", "photo", "connect", "no photos", "problem", "battery", "erase?"};
  const FlowState &s = flow.state();
  const rest::Report &r = rest::report();
  Serial.printf("awake for %u s after %s; display: %s %s; failures %u, crashes %u, icons %u\n", unsigned(now_s),
                rest::name(rest::wake()), screens[int(s.shown)], problem_code(s.problem), s.failures, s.crashes, flow.badges());
  Serial.printf("woken up %u times by itself, %u with the button; last sleep %u s of %u\n", unsigned(r.by_itself),
                unsigned(r.by_button), unsigned(r.last_seconds), unsigned(r.last_wanted));
  char ip[16];
  radio::address(ip);
  Serial.printf("network %s: own %s, phones %d, at home %s\n", radio::names().network, radio::created() ? "on" : "off", radio::phones(), *ip ? ip : "no");
  Serial.printf("free memory: %u KB, PSRAM %u KB; stack never used: %u bytes\n", unsigned(ESP.getFreeHeap() / 1024), unsigned(ESP.getFreePsram() / 1024),
                unsigned(uxTaskGetStackHighWaterMark(nullptr)));
  const Charge charge = ::battery::read();
  Serial.printf("battery: %d%%, %d mV\n", charge.percent, charge.millivolts);
#if HAS_USB
  Serial.printf("USB pin: %d\n", digitalRead(PIN_USB));
#endif
}

static void change_settings(const char *json, Flow &flow, Settings &settings, uint32_t now_s) {
  const SettingsResult result = read_settings(json, strlen(json), *find_panel(PF_PANEL), kFeatures, settings);
  if (!result.ok())
    Serial.printf("refused: %s\n", result.readable ? result.first : "this is not JSON");
  Serial.println(save_settings(internal::kSettings, settings) ? "saved" : "NOT saved");
  controls::use_light(settings.led);
  flow.configure(timing_of(settings), now_s);
}

void run(Flow &flow, Settings &settings, uint32_t now_s) {
  while (char *line = console::line()) {
    if (!strcmp(line, "status")) {
      print_status(flow, now_s);
    } else if (!strcmp(line, "settings")) {
      Buffer<char> json;
      if (write_settings(settings, json))
        Serial.println(json.data());
    } else if (!strncmp(line, "set ", 4)) {
      change_settings(line + 4, flow, settings, now_s);
    } else if (!strncmp(line, "press ", 6)) {
      console::press(atoi(line + 6));
    } else if (!strncmp(line, "every ", 6)) {
      every = atoi(line + 6);
      apply_every(settings);
      flow.configure(timing_of(settings), now_s);
    } else if (!strncmp(line, "usb ", 4)) {
      forced_usb = !strcmp(line + 4, "on") ? 1 : (!strcmp(line + 4, "off") ? 0 : -1);
    } else if (!strncmp(line, "battery ", 8)) {
      char *rest = nullptr;
      forced_percent = int8_t(strtol(line + 8, &rest, 10));
      forced_wakes = strtoul(rest, nullptr, 10);
      if (forced_wakes)
        forced_wakes++; // counted at every start
    } else if (!strncmp(line, "home ", 5)) {
      no_home = !strcmp(line + 5, "off");
      if (no_home)
        radio::leave_home();
    } else if (!strncmp(line, "card ", 5)) {
      card::hide(!strcmp(line + 5, "off"));
    } else if (!strcmp(line, "clock")) {
      board_clock::doubt();
    } else if (!strcmp(line, "crash")) {
      crash = true;
    } else if (!strcmp(line, "hang")) {
      while (true)
        delay(1000);
    } else {
      Serial.println("commands: status, settings, set JSON, press MS, every SECONDS, usb on|off|auto, battery PERCENT [N], home on|off, card on|off, clock, crash, hang");
    }
    Serial.println("done");
  }
}

} // namespace test
#endif
