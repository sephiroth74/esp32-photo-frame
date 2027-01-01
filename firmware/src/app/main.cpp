// The frame. What to do is decided by core/src/app/flow.cpp, as described in docs/DEVICE_UX.md: here it is done.
//
// There is no WiFi yet, so for now:
//   - the time is unknown: the photo changes at regular intervals, without the night pause
//   - there is no setup: the frame starts with the photos on the card
//   - holding NEXT for 3 seconds gives three red flashes, except to confirm the full reset
#include "board/battery.h"
#include "board/controls.h"
#include "display/display.h"
#include "board/features.h"
#include "board/photo.h"
#include "board/rest.h"
#include "storage/card.h"
#include "storage/internal.h"
#include "photoframe/screens.h"
#include "photoframe/state.h"
#include "app/test.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <unistd.h>
#include <utility>

using namespace pf;

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

constexpr size_t kInternalLimit = 64 * 1024; // larger blocks go to PSRAM
constexpr uint32_t kHungMs = 10 * 60 * 1000; // no photo takes so long
constexpr uint32_t kAttempt = 0x50484F54;

static const Panel &panel = *find_panel(PF_PANEL);
static Settings settings;
static Flow flow;
static Frame frame;
static PhotoPosition position; // of the photo on the display
static PhotoLabels labels;     // the same: date and name
static SavedState saved;       // as it is in the internal memory
static bool usb = false;
static Charge charge;
static BatteryLevel level = BatteryLevel::Ok;
static bool pulsing = false; // someone pressed the button: the LED says that the frame is working
static bool changed = false; // since the board woke up
static bool skip = false;    // the photo at position crashed the board
RTC_DATA_ATTR static bool card_full = false; // or write-protected: the last copy could not be saved

// The photo being opened, in memory that survives a crash: a photo that the decoder cannot stand must not stop the others.
struct Attempt {
  uint32_t mark;
  PhotoPosition position;
};
RTC_NOINIT_ATTR static uint8_t attempt_memory[sizeof(Attempt)] __attribute__((aligned(4)));
static Attempt &attempt = *reinterpret_cast<Attempt *>(attempt_memory);

static uint32_t now() { return uint32_t(esp_timer_get_time() / 1000000); }

static void *allocate_large(size_t bytes) {
  void *block = bytes <= kInternalLimit ? heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : nullptr;
  return block ? block : heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
}

// ---- Memory ----

// Written before working too: if the power goes out halfway, the next start knows.
static void remember() {
  const SavedState state = {flow.state(), position, labels, flow.busy()};
  if (state == saved)
    return;
  if (save_state(internal::kState, state))
    saved = state;
  else
    Serial.println("the state was NOT saved");
}

static bool read_copy() {
  FileReader file;
  return file.open(internal::kPhoto) == Status::Ok && pfr_load(file, panel, 0, frame) == Status::Ok;
}

static void keep(const PhotoPosition &reached, const PhotoLabels &texts) {
  const uint32_t from = millis();
  position = reached;
  labels = texts;
  skip = false;
  const PfrHeader header = pfr_header_for(frame, render_options(settings, panel).rotation);
  const bool ok = pfr_save(internal::kPhotoTemporary, internal::kPhoto, frame, header);
  if (!ok)
    unlink(internal::kPhoto); // the previous photo is no longer the one on the display
  remember();
  Serial.printf("copy %s, %u ms\n", ok ? "saved" : "NOT saved", unsigned(millis() - from));
}

// ---- Power ----

static void read_battery(bool was_empty) {
  charge = test::battery(battery::read());
  level = battery_level(charge, was_empty);
}

static bool usb_plugged() {
#if HAS_USB
  return test::usb(digitalRead(PIN_USB) == HIGH);
#else
  return test::usb(false);
#endif
}

static void check_usb() {
  static bool before = usb;
  const bool plugged = usb_plugged();
  if (plugged == before && plugged != usb) { // the same twice, one second apart
    usb = plugged;
    Serial.printf("USB %s\n", usb ? "plugged in" : "unplugged");
    flow.usb(usb, now());
  }
  before = plugged;
}

static void check_battery() {
  const BatteryLevel before = level;
  read_battery(flow.state().shown == Screen::Battery);
  if (level != before)
    flow.battery(level, now());
}

// ---- Button ----

static void receive(Gesture gesture) {
  if (gesture == Gesture::Long && (flow.busy() || flow.state().shown != Screen::ConfirmReset)) {
    controls::signal(Signal::Failure); // there is nothing to connect to
    gesture = Gesture::None;
  }
  pulsing = pulsing || gesture == Gesture::Short || gesture == Gesture::Reset;
  flow.gesture(gesture, now());
}

static void receive_gestures() {
  Gesture gesture;
  while (controls::next(gesture))
    receive(gesture);
}

// ---- Display ----

static bool start_refresh(const Frame &image) {
  const bool ok = display::begin(image);
  if (std::exchange(pulsing, false))
    controls::signal(Signal::None);
  Serial.printf("refresh %s\n", ok ? "started" : "NOT started");
  if (!ok)
    flow.display_failed(now());
  return ok;
}

static void finish_refresh() {
  const uint32_t from = millis();
  while (display::refreshing()) {
    receive_gestures();
    test::run(flow, settings, now()); // on battery there is no other moment: then it sleeps
    delay(10);
  }
  const bool ok = display::finish();
  Serial.printf("refresh %s, waited %u ms\n", ok ? "done" : "FAILED", unsigned(millis() - from));
  receive_gestures(); // before drawn(): the frame remembers only one of those received while it was busy
  ok ? flow.drawn(now()) : flow.display_failed(now());
}

static StatusBar status_bar() {
  StatusBar status;
  status.battery = charge.percent;
  status.usb = usb;
  status.badges = flow.badges();
  return status;
}

static void show_screen(Screen screen) {
  ScreenContent content;
  content.status = status_bar();
  content.problem = flow.state().problem;
  content.card = HAS_CARD;
  content.converts = kConvertsPhotos;
  if (frame.create(panel) != Status::Ok || !draw_screen(screen, content, panel, render_options(settings, panel).rotation, frame))
    Serial.println("the screen does NOT fit");
  Serial.printf("screen %d, problem %s\n", int(screen), problem_code(content.problem));
  if (start_refresh(frame))
    finish_refresh();
}

// ---- Photos ----

static Status convert(Reader &file, const Panel &panel, const RenderOptions &options, Frame &frame) {
  feedLoopWDT(); // ten minutes for each photo
  return render_photo(file, panel, options, frame);
}

// Loads a photo from the card into the frame, and moves reached there.
static Problem open_photo(bool next, PhotoPosition &reached, PhotoLabels &texts) {
  constexpr int kMostFaults = 3;
  Library library(library_config(settings, panel, card::kFolder, kConvertsPhotos ? test::convert(convert) : nullptr, kPhotoLimits));
  attempt.position = reached;
  for (int faults = 0; faults < kMostFaults; faults++) {
    feedLoopWDT();
    const uint32_t from = millis();
    const card::State state = card::start();
    if (state != card::State::Ready)
      return state == card::State::Missing ? Problem::CardMissing : Problem::CardUnreadable;
    attempt.mark = kAttempt;
    Library::Result result = Library::Result::Shown;
    if (next || library.load(attempt.position, frame) != Status::Ok)
      result = library.next(attempt.position, frame);
    attempt.mark = 0;
    card::stop();
    const Library::Outcome &outcome = library.outcome();
    if (outcome.converted)
      card_full = !outcome.saved;
    Serial.printf("photo \"%s\"%s: result %d, %s%s%s, %u ms\n", attempt.position.path, outcome.pair ? " in a pair" : "",
                  int(result), to_string(outcome.status),
                  outcome.known ? ", known" : "", outcome.converted ? (outcome.saved ? ", converted" : ", converted, NOT saved") : "",
                  unsigned(millis() - from));
    if (result != Library::Result::Failed) {
      reached = attempt.position;
      texts = outcome.labels;
      // Without photos there should be a screen that explains how to send them from the phone: it comes with the WiFi.
      return result == Library::Result::Shown ? Problem::None : Problem::PhotosUnreadable;
    }
    // Sometimes a good card stops answering, and a restart is enough. The same photo is tried once more, then the one after
    // it: that part of the card may be faulty.
    next = faults > 0 || (next && attempt.position == reached);
  }
  return Problem::CardUnreadable;
}

// While the display refreshes: if the next photo has to be converted, it is done now, and its copy on the card will be ready.
// Only the copy remains: if the settings or the photos change in the meantime, it is not used.
static void prepare_next() {
  if (!kConvertsPhotos || card_full || (level != BatteryLevel::Ok && !usb))
    return;
  Serial.println("preparing the next one");
  PhotoPosition next = position;
  PhotoLabels texts;
  open_photo(true, next, texts); // if it fails, people will know when it is its turn
}

// What people want to see over the photo.
static PhotoOverlay photo_overlay(const PhotoLabels &texts) {
  PhotoOverlay overlay;
  overlay.bar = settings.bar;
  overlay.status = status_bar();
  if (!settings.icons && !settings.bar)
    overlay.status.badges = 0;
  overlay.pair = !texts.second.empty();
  overlay.labels = shown_labels(settings, texts);
  overlay.place = settings.place;
  return overlay;
}

static void show_photo(bool next) {
  const bool from_card = next || !read_copy();
  PhotoPosition reached = position;
  PhotoLabels texts = labels;
  if (from_card) {
    const Problem problem = open_photo(next || skip, reached, texts);
    if (problem != Problem::None) {
      if (problem == Problem::PhotosUnreadable)
        position = reached; // the next time it goes on from there
      Serial.printf("no photo: %s\n", problem_code(problem));
      flow.photo_failed(problem, now());
      return;
    }
    flow.source_ok();
  }
  // Texts and icons are drawn on a second frame: the copy must be clean, and saving it takes three seconds. They are spent
  // during the refresh.
  const PhotoOverlay overlay = photo_overlay(texts);
  bool started;
  {
    Frame drawn;
    const bool over = !overlay.empty() && drawn.create(panel) == Status::Ok;
    if (over) {
      std::memcpy(drawn.data(), frame.data(), frame.bytes());
      draw_photo_overlay(overlay, panel, render_options(settings, panel).rotation, drawn);
    }
    started = start_refresh(over ? drawn : frame);
  }
  if (!started)
    return;
  if (from_card) {
    keep(reached, texts);
    prepare_next();
  }
  finish_refresh();
}

// ---- Commands ----

static void sleep_now() {
  // The answer of the LED, or a press that has just started, come first.
  while (!controls::idle())
    delay(10);
  Gesture gesture;
  while (controls::next(gesture))
    if (gesture != Gesture::None) {
      flow.boot(Boot::Button, level, usb, now());
      receive(gesture);
      return;
    }
  remember();
  const uint32_t seconds = test::sleep(flow.sleep_seconds());
  Serial.printf("sleeping for %u s%s\n", unsigned(seconds), changed ? "" : ", or as already planned");
  const bool stuck = controls::stop();
  rest::start(seconds, !changed, stuck);
}

static void run(Command command) {
  switch (command) {
  case Command::SignalOk: return controls::signal(Signal::Ok);
  case Command::SignalFailure: return controls::signal(Signal::Failure);
  case Command::Sleep: return sleep_now();
  case Command::JoinHome: return flow.home_failed(now());
  case Command::StartHotspot:
  case Command::StopNetwork: return;
  case Command::FactoryReset:
    Serial.println("full reset");
    internal::erase();
    esp_restart();
  default: break;
  }
  changed = true;
  switch (command) {
  case Command::ShowNextPhoto: return show_photo(true);
  case Command::ShowSamePhoto: return show_photo(false);
  case Command::DrawWelcome: return show_screen(Screen::Welcome);
  case Command::DrawConnect: return show_screen(Screen::Connect);
  case Command::DrawNoPhotos: return show_screen(Screen::NoPhotos);
  case Command::DrawBattery: return show_screen(Screen::Battery);
  case Command::DrawConfirmReset: return show_screen(Screen::ConfirmReset);
  default: return show_screen(Screen::Problem);
  }
}

static void run_commands() {
  Command command;
  remember();
  while (flow.next(command)) {
    feedLoopWDT();
    run(command);
    remember();
  }
  if (std::exchange(pulsing, false))
    controls::signal(Signal::None);
}

// ---- Start ----

static Boot boot_cause(rest::Wake wake, bool working) {
  switch (wake) {
  case rest::Wake::Timer: return Boot::Timer;
  case rest::Wake::Button:
  case rest::Wake::Released: return Boot::Button;
  case rest::Wake::Fault: return Boot::Crash;
  case rest::Wake::PowerOn: return working ? Boot::Crash : Boot::PowerOn;
  default: return Boot::PowerOn;
  }
}

void setup() {
  const rest::Wake wake = rest::wake();
  display::hold();
#if HAS_USB
  pinMode(PIN_USB, INPUT);
#endif
  Serial.setTxBufferSize(4096);
  Serial.setTxTimeoutMs(5); // nobody may be listening
  Serial.begin(115200);
  set_allocator(allocate_large, heap_caps_free);
  const esp_task_wdt_config_t watchdog = {.timeout_ms = kHungMs, .idle_core_mask = 0, .trigger_panic = true};
  esp_task_wdt_reconfigure(&watchdog);
  enableLoopWDT();

  const uint32_t from = millis();
  const bool ready = internal::start();
  const SettingsFile file = load_settings(internal::kSettings, panel, kFeatures, settings);
  test::start(settings);
  using controls::Held;
  controls::start(settings.led, wake == rest::Wake::Button ? Held::Woke : (rest::button_stuck() ? Held::Stuck : Held::No));
  const uint32_t lit = millis();

  SavedState state;
  state.position.round = esp_random();
  if (load_state(internal::kState, state))
    saved = state;
  position = state.position;
  labels = state.labels;
  state.flow.configured = true; // until there is a setup
  state.flow.home_wifi = false;
  if (wake == rest::Wake::Fault && attempt.mark == kAttempt) {
    attempt.position.path[PhotoPosition::kMostPath - 1] = 0;
    position = attempt.position;
    skip = true;
  }
  attempt.mark = 0;
  usb = usb_plugged();
  read_battery(state.flow.shown == Screen::Battery);
  static const char *const wakes[] = {"power on", "restart", "FAULT", "timer", "button", "button released"};
  Serial.printf("\n%s; memory %s, settings %d, from %u to %u ms; USB %d; battery %d%%, %d mV; last photo \"%s\"%s\n", wakes[int(wake)],
                ready ? "ready" : "FAULTY", int(file), unsigned(from), unsigned(lit), usb, charge.percent, charge.millivolts, position.path,
                skip ? ", skipped: it crashed the board" : "");
  Serial.printf("== frame: %s, ready ==\n", panel.name);

  flow = Flow(state.flow, settings.timing);
  flow.clock(-1);
  flow.boot(boot_cause(wake, state.working), level, usb, now());
  if (wake == rest::Wake::Released)
    flow.gesture(Gesture::None, now());
}

void loop() {
  static uint32_t second = 0;
  receive_gestures();
  if (now() != second) {
    second = now();
    check_usb();
    if (second % 60 == 0)
      check_battery();
    flow.tick(second);
  }
  run_commands();
  test::run(flow, settings, now());
  delay(10);
}
