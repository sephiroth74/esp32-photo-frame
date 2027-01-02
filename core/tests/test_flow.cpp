// Behaviour of the frame. Every row of the tables in docs/DEVICE_UX.md is checked here.
#include "photoframe/flow.h"
#include "photoframe/light.h"
#include "test_util.h"

using namespace pf;
using C = Command;
using S = Screen;

static const char *const kNames[] = {"Next",     "Same",    "Welcome", "Connect", "NoPhotos", "Problem", "Battery", "Confirm",
                                     "JoinHome", "Hotspot", "WiFiOff", "Ok",      "Error",    "Erase",   "Sleep"};

// Stands in for the board: runs the commands and keeps track.
struct Frame_ {
  Flow flow;
  uint32_t now = 1000;
  std::string log;
  // How photos and network answer.
  Problem photo = Problem::None;
  bool copy = false; // the current photo can be redrawn even without the source
  bool no_photos = false, source_down = false, home = true, same_address = true, panel_ok = true;
  int refreshes = 0;

  explicit Frame_(const FlowState &state = {}, const FlowConfig &config = {}) : flow(state, config) {}

  // Runs the queued commands while there are any. hold = stop once a refresh has started.
  std::string run(bool hold = false) {
    log.clear();
    C c;
    while (flow.next(c)) {
      log += (log.empty() ? "" : " ") + std::string(kNames[int(c)]);
      switch (c) {
      case C::ShowNextPhoto:
      case C::ShowSamePhoto:
        if (hold)
          return log;
        if (source_down && c == C::ShowNextPhoto) {
          flow.source_unreachable(photo, now += 5);
          break;
        }
        if ((photo != Problem::None && !(copy && c == C::ShowSamePhoto)) || no_photos) {
          flow.photo_failed(photo, now += 5);
          break;
        }
        done();
        break;
      case C::DrawWelcome:
      case C::DrawConnect:
      case C::DrawNoPhotos:
      case C::DrawProblem:
      case C::DrawBattery:
      case C::DrawConfirmReset:
        if (hold)
          return log;
        done();
        break;
      case C::JoinHome:
        if (hold)
          return log;
        home ? flow.home_joined(now += 3, same_address) : flow.home_failed(now += 20);
        break;
      default: break;
      }
    }
    return log;
  }
  void done() {
    refreshes++;
    panel_ok ? flow.drawn(now += 27) : flow.display_failed(now += 60);
  }
  std::string gesture(Gesture g) {
    flow.gesture(g, now);
    return run();
  }
  // Button wake-up and gesture.
  std::string wake(Gesture g, BatteryLevel level = BatteryLevel::Ok, bool usb = false) {
    flow.boot(Boot::Button, level, usb, now);
    const std::string before = run();
    const std::string after = gesture(g);
    return before.empty() ? after : before + " | " + after;
  }
  std::string boot(Boot cause, BatteryLevel level = BatteryLevel::Ok, bool usb = false) {
    flow.boot(cause, level, usb, now);
    return run();
  }
  std::string wait(uint32_t seconds) {
    flow.tick(now += seconds);
    return run();
  }
  S shown() const { return flow.state().shown; }
};

static FlowState at(S shown, bool home_wifi = true) {
  FlowState s;
  s.shown = shown;
  s.configured = shown != S::Welcome;
  s.home_wifi = home_wifi && s.configured;
  if (shown == S::Problem)
    s.problem = Problem::CardMissing;
  if (shown == S::Welcome || !home_wifi)
    s.shown_link = Link::Hotspot;
  return s;
}

static void expect(const std::string &got, const std::string &wanted, int line) {
  g_checks++;
  if (got != wanted) {
    g_failures++;
    std::printf("  FAILED line %d\n    expected: %s\n    got:      %s\n", line, wanted.c_str(), got.c_str());
  }
}
#define EXPECT(got, wanted) expect(got, wanted, __LINE__)

static Gesture hold_for(uint32_t ms) {
  Button b;
  b.press(5000);
  const Gesture early = b.poll(5000 + ms);
  const Gesture late = b.release(5000 + ms);
  return early != Gesture::None ? early : late;
}

static void test_button() {
  CHECK(hold_for(10) == Gesture::None); // bounce
  CHECK(hold_for(100) == Gesture::Short);
  CHECK(hold_for(2999) == Gesture::Short);
  CHECK(hold_for(3000) == Gesture::Long);
  CHECK(hold_for(9999) == Gesture::Long);
  CHECK(hold_for(10000) == Gesture::None);
  CHECK(hold_for(19999) == Gesture::None);
  CHECK(hold_for(20000) == Gesture::Reset);

  Button b;
  CHECK(b.led(0) == Led::Off);
  b.press(0);
  CHECK(b.led(0) == Led::White && b.led(149) == Led::White && b.led(150) == Led::Off);
  CHECK(b.led(2999) == Led::Off && b.led(3000) == Led::Blue && b.led(9999) == Led::Blue);
  CHECK(b.led(10000) == Led::RedBlink && b.led(19999) == Led::RedBlink && b.led(20000) == Led::Red);
  CHECK(b.poll(20000) == Gesture::Reset);
  CHECK(b.poll(20001) == Gesture::None && b.release(21000) == Gesture::None); // only once
  b.press(0xFFFFFF00u); // the millisecond counter restarts from zero every 49 days
  CHECK(b.release(3000) == Gesture::Long);
}

static void test_light() {
  constexpr Rgb off = {};
  const auto red = [](Rgb c) { return c.r > 0 && c.g == 0 && c.b == 0; };
  const auto blue = [](Rgb c) { return c.b > 0 && c.r == 0 && c.g == 0; };
  Light light;
  CHECK(light.color(Led::Off, 0) == off);
  light.signal(Signal::Ok, 1000);
  CHECK(blue(light.color(Led::Off, 1000)) && blue(light.color(Led::Off, 1499)) && light.color(Led::Off, 1500) == off);
  CHECK(!light.active()); // the board can sleep
  // Three red flashes, and no more.
  light.signal(Signal::Failure, 5000);
  int flashes = 0;
  bool lit = false;
  for (uint32_t t = 5000; t < 9000; t += 10) {
    const Rgb c = light.color(Led::Off, t);
    CHECK(c == off || red(c));
    flashes += !lit && !(c == off);
    lit = !(c == off);
  }
  CHECK(flashes == 3 && !lit);
  // It pulses without ever going off, until another signal.
  light.signal(Signal::Working, 0xFFFFFF00u);
  uint8_t least = 255, most = 0;
  for (uint32_t t = 0; t < 60000; t += 10) {
    const Rgb c = light.color(Led::Off, 0xFFFFFF00u + t);
    CHECK(blue(c));
    least = c.b < least ? c.b : least, most = c.b > most ? c.b : most;
  }
  CHECK(least < 6 && most > 30);
  // The button comes first, and then the signal goes on.
  CHECK(light.color(Led::White, 100) == (Rgb{20, 20, 20}) && red(light.color(Led::Red, 100)) && blue(light.color(Led::Off, 100)));
  int on = 0;
  for (uint32_t t = 0; t < 1000; t += 10)
    on += red(light.color(Led::RedBlink, t));
  CHECK(on == 50);
  light.signal(Signal::None, 100);
  CHECK(light.color(Led::Off, 100) == off);
}

static void test_schedule() {
  FlowConfig c; // every 4 hours, night 23-7
  CHECK(seconds_to_next_photo(c, 8 * 60) == 4 * 3600);
  CHECK(seconds_to_next_photo(c, 18 * 60 + 59) == 4 * 3600);
  CHECK(seconds_to_next_photo(c, 19 * 60) == 12 * 3600); // it would fall at 23: it moves to 7
  CHECK(seconds_to_next_photo(c, 22 * 60) == 9 * 3600);
  CHECK(seconds_to_next_photo(c, 3 * 60) == 4 * 3600); // 7 o'clock sharp is allowed
  CHECK(seconds_to_next_photo(c, 2 * 60) == 5 * 3600);
  CHECK(seconds_to_next_photo(c, -1) == 4 * 3600);
  c.night_start = 60, c.night_end = 6 * 60;
  CHECK(seconds_to_next_photo(c, 22 * 60) == 8 * 3600);
  c.night = false;
  CHECK(seconds_to_next_photo(c, 22 * 60) == 4 * 3600);
  c.by_itself = false;
  CHECK(seconds_to_next_photo(c, 22 * 60) == kNever && seconds_to_next_photo(c, -1) == kNever);
  for (int m = 0; m < 1440; m++) {
    FlowConfig d;
    const uint32_t landing = (m + seconds_to_next_photo(d, m) / 60) % 1440;
    CHECK(landing >= 7 * 60 && landing < 23 * 60);
  }
}

static void test_first_start() {
  Frame_ f;
  EXPECT(f.boot(Boot::PowerOn), "Hotspot Welcome");
  EXPECT(f.wait(599), "");
  EXPECT(f.wait(1), "WiFiOff Sleep");
  CHECK(f.flow.sleep_seconds() == 0 && f.shown() == S::Welcome);
  // Short and long turn the network back on without redrawing.
  EXPECT(f.wake(Gesture::Short), "Hotspot Ok");
  EXPECT(f.wait(600), "WiFiOff Sleep");
  EXPECT(f.wake(Gesture::Long), "Hotspot Ok");
  // Setup with home WiFi, then photos.
  f.flow.setup_done(true, f.now);
  EXPECT(f.run(), "Connect");
  CHECK(f.flow.link() == Link::Home);
  f.flow.photos_added(f.now);
  EXPECT(f.run(), "");
  f.flow.close_requested(f.now);
  EXPECT(f.run(), "WiFiOff Next Sleep");
  CHECK(f.shown() == S::Photo);

  Frame_ g; // without home WiFi and without photos
  g.boot(Boot::PowerOn);
  g.no_photos = true;
  g.flow.setup_done(false, g.now);
  EXPECT(g.run(), "Same NoPhotos");
  CHECK(g.flow.link() == Link::Hotspot);

  Frame_ m(at(S::Photo)); // the home WiFi is given up from the phone: the password of the other network is needed
  m.wake(Gesture::Long);
  m.flow.setup_done(false, m.now);
  EXPECT(m.run(), "Connect");
  CHECK(m.flow.link() == Link::Hotspot && !m.flow.state().home_wifi);

  Frame_ h; // setup completed while the display is still drawing
  h.flow.boot(Boot::PowerOn, BatteryLevel::Ok, false, h.now);
  EXPECT(h.run(true), "Hotspot Welcome");
  h.flow.setup_done(true, h.now);
  EXPECT(h.run(), "");
  h.flow.drawn(h.now += 27);
  EXPECT(h.run(), "Connect");
}

static void test_photo() {
  Frame_ f(at(S::Photo));
  EXPECT(f.boot(Boot::Timer), "Next Sleep");
  CHECK(f.flow.sleep_seconds() == 4 * 3600);
  EXPECT(f.wake(Gesture::Short), "Next Sleep");
  EXPECT(f.wake(Gesture::None), "Sleep"); // press cancelled
  EXPECT(f.boot(Boot::PowerOn), "Same Sleep"); // RST
  EXPECT(f.wake(Gesture::Long), "JoinHome Connect");
  EXPECT(f.gesture(Gesture::Short), "WiFiOff Same Sleep");
  f.wake(Gesture::Long);
  EXPECT(f.gesture(Gesture::Long), "WiFiOff Same Sleep");
  f.wake(Gesture::Long);
  EXPECT(f.wait(599), "");
  f.flow.activity(f.now); // someone is using the page: the countdown starts again
  EXPECT(f.wait(599), "");
  EXPECT(f.wait(1), "WiFiOff Same Sleep");
  // While the button is held it does not go back to sleep.
  f.flow.boot(Boot::Button, BatteryLevel::Ok, false, f.now);
  EXPECT(f.wait(15), "");
  EXPECT(f.gesture(Gesture::Short), "Next Sleep");

  Frame_ g(at(S::Photo, false)); // without home WiFi
  EXPECT(g.wake(Gesture::Long), "Hotspot Connect");
  CHECK(g.flow.link() == Link::Hotspot);
}

static void test_connect() {
  Frame_ f(at(S::Photo));
  f.home = false;
  EXPECT(f.wake(Gesture::Long), "JoinHome Hotspot Connect");
  CHECK(f.flow.link() == Link::HotspotHomeLost);
  EXPECT(f.gesture(Gesture::Short), "WiFiOff Same Sleep");

  f.home = true;
  f.wake(Gesture::Long);
  f.flow.network_lost(f.now); // down for a moment: same address, no refresh
  EXPECT(f.run(), "JoinHome Ok");
  f.same_address = false;
  f.flow.network_lost(f.now);
  EXPECT(f.run(), "JoinHome Connect");
  f.home = false;
  f.flow.network_lost(f.now);
  EXPECT(f.run(), "JoinHome Hotspot Connect");
  f.flow.setup_done(true, f.now); // new password set from the phone
  EXPECT(f.run(), "Connect");
  CHECK(f.flow.link() == Link::Home);
  f.flow.photo_chosen(f.now); // "Show now": the network stays on
  EXPECT(f.run(), "Same");
  EXPECT(f.wait(600), "WiFiOff Sleep");
}

static void test_no_photos() {
  Frame_ f(at(S::Photo));
  f.no_photos = true;
  EXPECT(f.boot(Boot::Timer), "Next JoinHome NoPhotos");
  EXPECT(f.wait(600), "WiFiOff Sleep");
  CHECK(f.flow.sleep_seconds() == 4 * 3600);
  EXPECT(f.boot(Boot::Timer), "Next Sleep"); // it checks again by itself, without a refresh
  EXPECT(f.wake(Gesture::Short), "Next JoinHome Ok");
  EXPECT(f.wait(600), "WiFiOff Sleep");
  EXPECT(f.wake(Gesture::Long), "Next JoinHome Ok");
  f.flow.upload(true, f.now);
  f.no_photos = false;
  f.flow.photos_added(f.now);
  EXPECT(f.run(), ""); // drawn once the upload is over
  EXPECT(f.wait(2000), "");
  f.flow.upload(false, f.now);
  EXPECT(f.run(), "Next");
  EXPECT(f.wait(600), "WiFiOff Sleep");

  Frame_ g(at(S::NoPhotos)); // the router gave another address: the code must be redrawn
  g.no_photos = true;
  g.same_address = false;
  EXPECT(g.wake(Gesture::Short), "Next JoinHome NoPhotos");
  Frame_ sent(at(S::NoPhotos)); // the phone says which photo to show
  sent.no_photos = true;
  EXPECT(sent.wake(Gesture::Long), "Next JoinHome Ok");
  sent.no_photos = false;
  sent.flow.photo_chosen(sent.now);
  EXPECT(sent.run(), "Same");
  CHECK(sent.shown() == S::Photo);
  Frame_ h(at(S::NoPhotos));
  h.no_photos = true;
  h.home = false;
  EXPECT(h.wake(Gesture::Short), "Next JoinHome Hotspot NoPhotos");
  CHECK(h.flow.state().shown_link == Link::HotspotHomeLost);
}

static void test_problem() {
  Frame_ f(at(S::Photo));
  f.photo = Problem::CardMissing;
  EXPECT(f.wake(Gesture::Short), "Next Problem Sleep"); // whoever presses wants an explanation
  CHECK(f.flow.sleep_seconds() == 3600 && f.flow.state().problem == Problem::CardMissing);
  EXPECT(f.boot(Boot::Timer), "Next Sleep"); // same problem: no refresh
  EXPECT(f.wake(Gesture::Short), "Next Error Sleep"); // but whoever presses gets an answer from the LED
  f.photo = Problem::PhotosUnreadable;
  EXPECT(f.wake(Gesture::Short), "Next Problem Sleep");
  EXPECT(f.wake(Gesture::Long), "JoinHome Connect");
  f.photo = Problem::None;
  EXPECT(f.gesture(Gesture::Short), "WiFiOff Same Sleep");
  CHECK(f.flow.state().problem == Problem::None);

  const char *const codes[] = {"", "SD-01", "SD-02", "IMG-01", "NET-01", "DRV-01", "DRV-02", "SYS-01"};
  for (int i = 0; i <= int(Problem::Internal); i++)
    CHECK(std::string(problem_code(Problem(i))) == codes[i]);
}

static void test_source_unreachable() {
  Frame_ f(at(S::Photo));
  f.source_down = true;
  f.photo = Problem::Network;
  EXPECT(f.boot(Boot::Timer), "Next Sleep");
  EXPECT(f.wake(Gesture::Short), "Next Error Sleep");
  CHECK(f.flow.badges() == 0);
  f.photo = Problem::None; // the same photo can be redrawn
  f.flow.boot(Boot::Timer, BatteryLevel::Ok, false, f.now);
  Command c;
  CHECK(f.flow.next(c) && c == C::ShowNextPhoto);
  f.flow.source_unreachable(Problem::Network, f.now);
  EXPECT(f.run(), "Same Sleep"); // third attempt: the icon appears
  CHECK(f.flow.badges() == kBadgeWifi);
  f.flow.boot(Boot::Timer, BatteryLevel::Ok, false, f.now);
  CHECK(f.flow.next(c));
  f.flow.source_unreachable(Problem::Network, f.now);
  EXPECT(f.run(), "Sleep"); // the icon is already there
  f.flow.source_ok();
  CHECK(f.flow.badges() == 0);

  Frame_ g(at(S::Photo)); // Drive sign-in expired: the icon appears at once
  g.flow.boot(Boot::Timer, BatteryLevel::Low, false, g.now);
  CHECK(g.flow.next(c));
  g.flow.source_unreachable(Problem::DriveLogin, g.now);
  EXPECT(g.run(), "Same Sleep");
  CHECK(g.flow.badges() == (kBadgeDrive | kBadgeBattery));

  Frame_ h(at(S::NoPhotos)); // nothing to show: it becomes a problem
  h.source_down = true;
  h.photo = Problem::DriveUnreachable;
  EXPECT(h.boot(Boot::Timer), "Next Problem Sleep");

  Frame_ i(at(S::Photo)); // it goes on with the photos already downloaded
  for (int change = 1; change <= 4; change++) {
    EXPECT(i.boot(Boot::Timer), "Next Sleep");
    CHECK(i.flow.badges() == (change > 3 ? kBadgeDrive : 0));
    i.flow.source_late(Problem::DriveUnreachable);
  }
  i.flow.source_ok();
  CHECK(i.flow.badges() == 0);
  i.flow.source_late(Problem::DriveLogin);
  CHECK(i.flow.badges() == kBadgeDrive);
}

static void test_battery_level() {
  using L = BatteryLevel;
  CHECK(battery_level({}, false) == L::Ok && battery_level({}, true) == L::Ok); // no sensor
  CHECK(battery_level({100, 4180}, false) == L::Ok && battery_level({21, 3740}, false) == L::Ok);
  CHECK(battery_level({20, 3730}, false) == L::Low && battery_level({5, 3610}, false) == L::Low);
  CHECK(battery_level({4, 3600}, false) == L::Empty);
  CHECK(battery_level({30, 3440}, false) == L::Empty); // an old battery: the voltage drops before the percentage
  CHECK(battery_level({0, 4100}, false) == L::Ok);     // the sensor has just been powered
  CHECK(battery_level({9, 3680}, true) == L::Empty && battery_level({9, 3680}, false) == L::Low);
  CHECK(battery_level({10, 3690}, true) == L::Low && battery_level({12, 3590}, true) == L::Empty);
  // While it runs down it goes through the three levels only once, and the same when it charges.
  const int volts[] = {3270, 3610, 3690, 3710, 3730, 3750, 3770, 3790, 3800, 3820, 3840,
                       3850, 3870, 3910, 3950, 3980, 4020, 4080, 4110, 4150, 4200}; // every 5%
  L level = L::Ok;
  int changes = 0;
  for (int i = 20; i >= -20; i--) {
    const int step = i < 0 ? -i : i;
    const L now = battery_level({step * 5, volts[step]}, level == L::Empty);
    changes += now != level;
    level = now;
  }
  CHECK_MSG(changes == 4 && level == L::Ok, "%d changes", changes);
}

static void test_battery() {
  Frame_ f(at(S::Photo));
  EXPECT(f.boot(Boot::Timer, BatteryLevel::Empty), "Battery Sleep");
  CHECK(f.flow.sleep_seconds() == 6 * 3600);
  EXPECT(f.boot(Boot::Timer, BatteryLevel::Empty), "Sleep");
  EXPECT(f.wake(Gesture::Short, BatteryLevel::Empty), "Error Sleep");
  EXPECT(f.wake(Gesture::Long, BatteryLevel::Empty), "Error Sleep");
  EXPECT(f.wake(Gesture::Short, BatteryLevel::Empty, true), "Same JoinHome"); // cable plugged in
  Frame_ g(at(S::Battery));
  EXPECT(g.boot(Boot::Timer, BatteryLevel::Ok), "Same Sleep");
  Frame_ h(at(S::Photo)); // it runs out while Connect is open
  h.wake(Gesture::Long);
  h.flow.battery(BatteryLevel::Empty, h.now);
  EXPECT(h.run(), "Battery WiFiOff Sleep");
  Frame_ u;
  u.boot(Boot::PowerOn, BatteryLevel::Empty);
  CHECK(u.shown() == S::Battery);
  EXPECT(u.boot(Boot::Timer, BatteryLevel::Ok), "Hotspot Welcome"); // not set up yet
  Frame_ c(at(S::Photo)); // with the cable plugged in there is nothing to do about it
  c.flow.boot(Boot::Button, BatteryLevel::Low, true, c.now);
  CHECK(c.flow.badges() == 0);
  c.flow.usb(false, c.now);
  CHECK(c.flow.badges() == kBadgeBattery);
}

// The photo changes only when the button is pressed.
static void test_button_only() {
  FlowConfig config;
  config.by_itself = false;
  Frame_ f(at(S::Photo), config);
  EXPECT(f.wake(Gesture::Short), "Next Sleep");
  CHECK(f.flow.sleep_seconds() == 0);
  EXPECT(f.wake(Gesture::None, BatteryLevel::Ok, true), "JoinHome"); // on USB power it stays awake, but the photo stays too
  EXPECT(f.wait(30 * 24 * 3600), "");
  EXPECT(f.gesture(Gesture::Short), "Next");
}

// The bar with the day: it is drawn again once a day, and the photo changes when it would have changed anyway.
static void test_new_day() {
  FlowConfig c; // night 23-7
  CHECK(seconds_to_new_day(c, 600, true) == kNever);
  c.daily = true;
  CHECK(seconds_to_new_day(c, -1, true) == kNever);
  CHECK(seconds_to_new_day(c, 10 * 60, true) == 21 * 3600 && seconds_to_new_day(c, 10 * 60, false) == 21 * 3600);
  CHECK(seconds_to_new_day(c, 3 * 60, true) == 28 * 3600 && seconds_to_new_day(c, 3 * 60, false) == 4 * 3600); // drawn at 3, it is right
  CHECK(seconds_to_new_day(c, 7 * 60, false) == 24 * 3600);
  c.night = false;
  CHECK(seconds_to_new_day(c, 23 * 60 + 59, true) == 3 * 60 && seconds_to_new_day(c, 1, true) == 1441 * 60);

  // Two days between two photos: at 7 only the day changes.
  FlowConfig slow;
  slow.interval_s = 48 * 3600, slow.daily = true;
  Frame_ f(at(S::Photo), slow);
  f.flow.clock(10 * 60);
  EXPECT(f.boot(Boot::Timer), "Next Sleep");
  CHECK(f.flow.sleep_seconds() == 21 * 3600 && f.flow.state().photo_left == 27 * 3600);
  EXPECT(f.wake(Gesture::None), "Sleep"); // nothing happened: the plan does not change
  CHECK(f.flow.state().photo_left == 27 * 3600);
  Frame_ g(f.flow.state(), slow); // it is really another start
  g.flow.clock(7 * 60);
  EXPECT(g.boot(Boot::Timer), "Same Sleep");
  CHECK(g.flow.sleep_seconds() == 24 * 3600 && g.flow.state().photo_left == 3 * 3600);
  EXPECT(g.boot(Boot::Timer), "Same Sleep");
  CHECK(g.flow.sleep_seconds() == 3 * 3600 && g.flow.state().photo_left == 0);
  g.flow.clock(10 * 60);
  EXPECT(g.boot(Boot::Timer), "Next Sleep");
  CHECK(g.flow.sleep_seconds() == 21 * 3600);
  EXPECT(g.wake(Gesture::Short), "Next Sleep"); // another photo: it starts waiting again
  CHECK(g.flow.state().photo_left == 27 * 3600);

  // Only with the button: the day changes anyway.
  FlowConfig manual = slow;
  manual.by_itself = false;
  Frame_ h(at(S::Photo), manual);
  h.flow.clock(10 * 60);
  EXPECT(h.wake(Gesture::Short), "Next Sleep");
  CHECK(h.flow.sleep_seconds() == 21 * 3600 && h.flow.state().photo_left == kNever);
  h.flow.clock(7 * 60);
  EXPECT(h.boot(Boot::Timer), "Same Sleep");
  CHECK(h.flow.sleep_seconds() == 24 * 3600 && h.flow.state().photo_left == kNever);

  // Photos that change often bring the new day with them, even if it comes some minutes late.
  FlowConfig often;
  often.daily = true;
  for (int minute = 0; minute < 1440; minute += 7) {
    Frame_ o(at(S::Photo), often);
    o.flow.clock(minute);
    EXPECT(o.boot(Boot::Timer), "Next Sleep");
    CHECK(o.flow.state().photo_left == 0 && o.flow.sleep_seconds() == seconds_to_next_photo(often, minute));
  }
  often.night = false;
  often.interval_s = 3600;
  Frame_ o(at(S::Photo), often);
  o.flow.clock(23 * 60 + 30);
  EXPECT(o.boot(Boot::Timer), "Next Sleep");
  CHECK(o.flow.sleep_seconds() == 3600 && o.flow.state().photo_left == 0);

  // With the cable.
  Frame_ u(at(S::Photo), slow);
  u.flow.clock(22 * 60);
  EXPECT(u.wake(Gesture::Short, BatteryLevel::Ok, true), "Next JoinHome");
  const uint32_t before = u.flow.next_change(u.now);
  EXPECT(u.wait(9 * 3600 - 40), "");
  u.flow.clock(7 * 60);
  EXPECT(u.wait(40), "Same");
  CHECK_MSG(before - u.flow.next_change(u.now) - 9 * 3600 < 60, "%u", unsigned(before - u.flow.next_change(u.now)));
  EXPECT(u.wait(24 * 3600 - 1), "");
  EXPECT(u.wait(1), "Same");
  EXPECT(u.wait(15 * 3600), "Next");

  // The time arrives later. Connect has no day on it.
  Frame_ v(at(S::Photo), manual);
  EXPECT(v.wake(Gesture::None, BatteryLevel::Ok, true), "JoinHome");
  EXPECT(v.wait(3600), "");
  v.flow.clock(6 * 60);
  EXPECT(v.wait(1), "");
  EXPECT(v.gesture(Gesture::Long), "Connect");
  v.flow.activity(v.now += 3500);
  EXPECT(v.wait(200), "");
  EXPECT(v.gesture(Gesture::Short), "Same");

  // If the same photo cannot be drawn, nothing else changes.
  Frame_ w(at(S::Photo), slow);
  w.flow.clock(10 * 60);
  w.boot(Boot::Timer);
  w.photo = Problem::CardMissing;
  w.flow.clock(7 * 60);
  EXPECT(w.boot(Boot::Timer), "Same Sleep");
  CHECK(w.shown() == S::Photo);
}

static void test_usb() {
  Frame_ f(at(S::Photo));
  f.flow.clock(12 * 60);
  EXPECT(f.wake(Gesture::None, BatteryLevel::Ok, true), "JoinHome"); // awake and reachable, photo unchanged
  EXPECT(f.wait(3600), "");
  EXPECT(f.wait(3 * 3600), "Next");
  FlowConfig fast;
  fast.interval_s = 900;
  f.flow.configure(fast, f.now);
  CHECK(f.flow.next_change(f.now) == 900);
  EXPECT(f.wait(899), "");
  CHECK(f.flow.next_change(f.now) == 1 && f.flow.next_change(f.now + 5) == 0);
  EXPECT(f.wait(1), "Next");
  EXPECT(f.gesture(Gesture::Long), "Connect"); // the network is already up
  EXPECT(f.wait(600), "Same");
  f.flow.usb(false, f.now);
  EXPECT(f.run(), "WiFiOff Sleep");

  Frame_ g(at(S::Photo)); // home WiFi is missing: retry every 5 minutes
  g.home = false;
  EXPECT(g.wake(Gesture::None, BatteryLevel::Ok, true), "JoinHome");
  EXPECT(g.wait(299), "");
  EXPECT(g.wait(1), "JoinHome");
  EXPECT(g.gesture(Gesture::Long), "JoinHome Hotspot Connect");
  g.home = true;
  EXPECT(g.gesture(Gesture::Short), "Same WiFiOff"); // done, back to looking for the home network
  EXPECT(g.wait(300), "JoinHome");

  Frame_ h(at(S::Photo)); // gesture during the background connection
  h.flow.boot(Boot::Button, BatteryLevel::Ok, true, h.now);
  h.flow.gesture(Gesture::None, h.now);
  EXPECT(h.run(true), "JoinHome");
  h.flow.gesture(Gesture::Short, h.now);
  EXPECT(h.run(), "");
  h.flow.home_joined(h.now, true);
  EXPECT(h.run(), "Next");
}

static void test_queue_and_upload() {
  Frame_ f(at(S::Photo));
  f.flow.boot(Boot::Button, BatteryLevel::Ok, false, f.now);
  f.flow.gesture(Gesture::Short, f.now);
  EXPECT(f.run(true), "Next");
  f.flow.gesture(Gesture::Short, f.now); // three presses during the refresh: one counts
  f.flow.gesture(Gesture::Short, f.now);
  f.flow.gesture(Gesture::Short, f.now);
  EXPECT(f.run(), "");
  f.flow.drawn(f.now += 27);
  EXPECT(f.run(), "Next Sleep");

  f.wake(Gesture::Long);
  f.flow.upload(true, f.now);
  EXPECT(f.gesture(Gesture::Short), "Error");
  EXPECT(f.wait(1200), "");
  f.flow.upload(false, f.now);
  EXPECT(f.run(), "");
  EXPECT(f.wait(600), "WiFiOff Same Sleep");
}

// The message opened with NEXT stays for an hour, then the photo comes back.
static void test_photo_returns() {
  Frame_ f(at(S::NoPhotos));
  f.wake(Gesture::Short); // now there is a current photo
  f.copy = true;
  f.photo = Problem::CardMissing;
  EXPECT(f.wake(Gesture::Short), "Next Problem Sleep");
  CHECK(f.flow.sleep_seconds() == 3600);
  EXPECT(f.wake(Gesture::Short), "Next Error Sleep"); // whoever tries again sees it again
  EXPECT(f.boot(Boot::Timer), "Next Same Sleep");
  CHECK(f.shown() == S::Photo && f.flow.badges() == kBadgeCard);
  EXPECT(f.boot(Boot::Timer), "Next Sleep");
  f.wake(Gesture::Short);
  f.copy = false; // not even the copy can be read: the problem stays, without insisting
  EXPECT(f.boot(Boot::Timer), "Next Same Sleep");
  CHECK(f.shown() == S::Problem);
  EXPECT(f.boot(Boot::Timer), "Next Sleep");

  Frame_ u(at(S::NoPhotos)); // the same on USB power
  u.wake(Gesture::Short, BatteryLevel::Ok, true);
  u.copy = true;
  u.photo = Problem::CardMissing;
  EXPECT(u.gesture(Gesture::Short), "Next Problem");
  EXPECT(u.wait(3599), "");
  EXPECT(u.wait(1), "Next Same");
}

// SD removed while there is a photo: if the change starts by itself the photo stays, then an icon appears.
static void test_card_removed() {
  for (Problem p : {Problem::CardMissing, Problem::CardUnreadable, Problem::PhotosUnreadable}) {
    Frame_ f(at(S::Photo));
    Command c;
    for (int i = 1; i <= 5; i++) {
      f.flow.boot(Boot::Timer, BatteryLevel::Ok, false, f.now);
      CHECK(f.flow.next(c) && c == C::ShowNextPhoto);
      f.flow.photo_failed(p, f.now);
      EXPECT(f.run(), i == 3 ? "Same Sleep" : "Sleep");
      CHECK(f.shown() == S::Photo && f.flow.badges() == (i >= 3 ? kBadgeCard : 0));
    }
    f.photo = p;
    EXPECT(f.wake(Gesture::Short), "Next Problem Sleep");
    f.photo = Problem::None; // SD back in
    f.flow.source_ok();
    EXPECT(f.wake(Gesture::Short), "Next Sleep");
    CHECK(f.flow.badges() == 0);
  }
}

static void test_reset() {
  for (S s : {S::Welcome, S::Photo, S::Connect, S::NoPhotos, S::Problem}) {
    const std::string back = s == S::Welcome ? "Hotspot Welcome" : "Same Sleep";
    Frame_ f(at(s));
    EXPECT(f.wake(Gesture::Reset), "Confirm");
    CHECK(f.shown() == S::ConfirmReset);
    EXPECT(f.wait(3), "");
    EXPECT(f.gesture(Gesture::Long), "Erase");
    CHECK(!f.flow.state().configured && f.shown() == S::None);

    Frame_ g(at(s)); // short cancels
    g.wake(Gesture::Reset);
    EXPECT(g.gesture(Gesture::Short), back);

    Frame_ h(at(s)); // doing nothing cancels too
    h.wake(Gesture::Reset);
    EXPECT(h.wait(119), "");
    EXPECT(h.wait(1), back);

    Frame_ r(at(s)); // and so does RST
    r.wake(Gesture::Reset);
    EXPECT(r.boot(Boot::PowerOn), back);
  }
  Frame_ f(at(S::Photo));
  f.flow.boot(Boot::Button, BatteryLevel::Ok, false, f.now);
  f.flow.gesture(Gesture::Reset, f.now);
  EXPECT(f.run(true), "Confirm");
  f.flow.gesture(Gesture::Long, f.now); // pressed before seeing the question: it does not count
  f.flow.drawn(f.now += 27);
  EXPECT(f.run(), "");
  EXPECT(f.wait(2), "");
  EXPECT(f.gesture(Gesture::Long), ""); // started before the question was complete
  EXPECT(f.gesture(Gesture::Reset), ""); // another 20 seconds erase nothing
  EXPECT(f.gesture(Gesture::None), "");  // press cancelled: the question stays
  CHECK(f.shown() == S::ConfirmReset && f.flow.state().configured);
  f.flow.photos_added(f.now); // what arrives from the phone waits
  f.flow.usb(true, f.now);
  EXPECT(f.run(), "");
  EXPECT(f.gesture(Gesture::Short), "Same JoinHome");

  Frame_ b(at(S::Battery)); // empty battery: the cable is needed
  EXPECT(b.wake(Gesture::Reset, BatteryLevel::Empty), "Error Sleep");
  EXPECT(b.wake(Gesture::Reset, BatteryLevel::Empty, true), "Confirm");

  Frame_ u(at(S::Photo)); // not during an upload
  u.wake(Gesture::Long);
  u.flow.upload(true, u.now);
  EXPECT(u.gesture(Gesture::Reset), "Error");

  Frame_ q(at(S::Photo)); // requested during a refresh, and not overridden by a later press
  q.flow.boot(Boot::Timer, BatteryLevel::Ok, false, q.now);
  q.run(true);
  q.flow.gesture(Gesture::Reset, q.now);
  q.flow.gesture(Gesture::Short, q.now);
  q.flow.drawn(q.now += 27);
  EXPECT(q.run(), "Confirm");
  Frame_ j(at(S::Photo)); // requested while joining the WiFi: Connect is not drawn
  j.flow.boot(Boot::Button, BatteryLevel::Ok, false, j.now);
  j.flow.gesture(Gesture::Long, j.now);
  EXPECT(j.run(true), "JoinHome");
  j.flow.gesture(Gesture::Reset, j.now);
  j.flow.home_joined(j.now += 3, true);
  EXPECT(j.run(), "Confirm");
}

static void test_faults() {
  Frame_ f(at(S::Photo)); // the panel does not respond
  f.panel_ok = false;
  EXPECT(f.boot(Boot::Timer), "Next Error Sleep");
  CHECK(f.flow.sleep_seconds() == 3600);
  f.panel_ok = true;
  EXPECT(f.boot(Boot::Timer), "Same Sleep");

  FlowState s = at(S::Photo); // it always restarts while loading the photo
  std::string log;
  for (int i = 0; i < 3; i++) {
    Frame_ g(s);
    g.flow.boot(Boot::Crash, BatteryLevel::Ok, false, g.now);
    log += g.run(true) + ";";
    s = g.flow.state();
  }
  EXPECT(log, "Same;Same;Problem;");
  Frame_ g(s);
  EXPECT(g.boot(Boot::Crash), "Sleep"); // not even Problem was drawn: one attempt per hour
  CHECK(g.flow.sleep_seconds() == 3600);
  EXPECT(g.boot(Boot::Timer), "Next Sleep");
  CHECK(g.flow.state().crashes == 0);

  FlowState u; // same trouble before setup
  u.crashes = 2;
  Frame_ h(u);
  EXPECT(h.boot(Boot::Crash), "Problem Sleep");
  EXPECT(h.wake(Gesture::Long), "Hotspot Welcome");
}

int main() {
  test_button();
  test_light();
  test_schedule();
  test_first_start();
  test_photo();
  test_connect();
  test_no_photos();
  test_problem();
  test_source_unreachable();
  test_battery_level();
  test_battery();
  test_button_only();
  test_new_day();
  test_usb();
  test_queue_and_upload();
  test_card_removed();
  test_photo_returns();
  test_reset();
  test_faults();
  return test_result();
}
