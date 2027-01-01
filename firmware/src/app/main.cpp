// The frame. What to do is decided by core/src/app/flow.cpp, as described in docs/DEVICE_UX.md: here it is done.
//
// The phone is answered by src/network/web.cpp from a task of its own; what changes the frame is done here.
#include "board/battery.h"
#include "board/clock.h"
#include "board/controls.h"
#include "display/display.h"
#include "board/features.h"
#include "board/photo.h"
#include "board/rest.h"
#include "storage/internal.h"
#include "storage/store.h"
#include "storage/vault.h"
#include "network/radio.h"
#include "network/web.h"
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

constexpr size_t kInternalLimit = 64 * 1024;   // larger blocks go to PSRAM
constexpr size_t kInternalReserve = 70 * 1024; // for the WiFi, which cannot use PSRAM
constexpr uint32_t kHungMs = 10 * 60 * 1000; // no photo takes so long
constexpr uint32_t kAttempt = 0x50484F54;

static const Panel &panel = *find_panel(PF_PANEL);
static Settings settings;
static Flow flow;
static Frame frame;
static PhotoPosition position; // of the last photo that came in its turn
static PhotoPaths shown;       // on the display: another one, if people chose it
static PhotoLabels labels;     // the same: date and name
static char choice[PhotoPosition::kMostPath] = ""; // the photo that people have just chosen, until it is shown
static bool choosing = false;  // it is being prepared, while the display shows something else
static SavedState saved;       // as it is in the internal memory
static bool usb = false;
static Charge charge;
static BatteryLevel level = BatteryLevel::Ok;
static bool pulsing = false; // someone pressed the button: the LED says that the frame is working
static bool changed = false; // since the board woke up
static bool skip = false;    // the photo at position crashed the board
static Problem trouble = Problem::None; // of the last photo that was looked for
static bool card_in = false;
static int card_photos = -1;       // in the chosen folder, the last time it was searched
static bool usage_known = false;   // tell_phone() has already measured how much of the internal memory is used
static bool picture_known = false; // tell_phone() has already looked at the picture kept in the internal memory
static char code[Access::kCodeSize] = ""; // on the display, when it explains how to connect, and the address where it is valid
static uint32_t code_address = 0;

static bool joining = false;      // the home WiFi was asked for, and has not answered yet
static bool at_home = false;      // connected to it
static bool only_clock = false;   // but just to correct the clock
static uint32_t close_own_at = 0; // the phone needs a moment to read the last answer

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
  const bool fits = bytes <= kInternalLimit && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > bytes + kInternalReserve;
  void *block = fits ? heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : nullptr;
  return block ? block : heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
}

// ---- Memory ----

// Written before working too: if the power goes out halfway, the next start knows.
static void remember() {
  SavedState state = {flow.state(), position, shown, labels, {}, code_address, flow.busy()};
  strlcpy(state.code, code, sizeof(state.code));
  if (state == saved)
    return;
  if (save_state(internal::kState, state))
    saved = state;
  else
    Serial.println("the state was NOT saved");
}

// What open_photo() found.
struct Opened {
  PhotoPosition position;
  PhotoPaths paths;
  PhotoLabels labels;
  bool chosen = false; // it was not its turn: the next one does not change
  bool sent = false;   // it has just arrived from the phone, and takes the place of those before
};

// In the internal memory only the photos on the display remain.
static void forget_others() {
  if (store::start(settings.source) == card::State::Ready)
    Library(library_config(settings, panel, store::folder(settings.source), nullptr)).erase_others(shown);
  store::stop();
  usage_known = false;
}

static void keep(const Opened &photo) {
  const uint32_t from = millis();
  if (!photo.chosen)
    position = photo.position;
  shown = photo.paths;
  labels = photo.labels;
  skip = false;
  const bool ok = internal::save_photo(frame, render_options(settings, panel).rotation, look_of(settings, panel));
  picture_known = usage_known = false;
  remember();
  if (photo.sent)
    forget_others();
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
  pulsing = pulsing || gesture != Gesture::None;
  flow.gesture(gesture, now());
}

static void receive_gestures() {
  Gesture gesture;
  while (controls::next(gesture))
    receive(gesture);
}

// ---- Settings ----

static void use_settings(const Settings &chosen) {
  const bool other_times = !(timing_of(chosen) == timing_of(settings)), other_source = chosen.source != settings.source;
  if (strcmp(chosen.folder, settings.folder))
    card_photos = -1; // those of the other folder
  settings = chosen;
  Serial.printf("settings from the phone %s\n", save_settings(internal::kSettings, settings) ? "saved" : "NOT saved");
  controls::use_light(settings.led);
  board_clock::start(settings.time_zone);
  if (other_times)
    flow.configure(timing_of(settings), now());
  if (!other_source)
    return;
  // The photo on the display is not among these: it stays there until the next change, or until people ask for a new one.
  position = {};
  position.round = esp_random();
  shown = {};
  labels = {};
  choice[0] = 0;
  skip = false;
  trouble = Problem::None;
  internal::forget_look();
  picture_known = false;
  flow.source_ok();
  flow.photos_added(now());
}

// ---- Network ----

static void tell_phone();
static void look_at_card();
static void change_behind(bool next);

static void arrive_home() {
  at_home = true;
  char ip[16];
  radio::address(ip);
  Serial.printf("WiFi: at home, %s, %d dBm\n", ip, radio::dbm());
  board_clock::ask_internet();
}

static void join_home() {
  JoinRequest home;
  if (!vault::load_home(home))
    return flow.home_failed(now());
  test::home(home);
  joining = true;
  if (!only_clock) // otherwise it is already joining
    radio::join(home, true);
  only_clock = false;
}

static void create_network() {
  FoundNetwork found[radio::kMostFound];
  radio::look_around(found, false);
  radio::create(vault::hotspot_password());
  tell_phone();
  web::start();
}

static void stop_network() {
  delay(300); // the last answer to the phone must leave
  web::stop();
  radio::stop();
  joining = at_home = only_clock = false;
  close_own_at = 0;
}

static bool shows_code() { return flow.state().shown == Screen::Connect || flow.state().shown == Screen::NoPhotos; }

static void watch_network() {
  if (close_own_at && now() >= close_own_at) {
    close_own_at = 0;
    radio::close_created();
  }
  if (web::trying())
    return;
  const Joining state = radio::state();
  if (joining && state != Joining::Trying) {
    joining = false;
    if (state == Joining::Joined) {
      if (!at_home)
        arrive_home();
      if (!card_in)
        look_at_card(); // the photo may have been drawn from the copy in the internal memory
      tell_phone();
      web::start();
      flow.home_joined(now(), shows_code() && *code && code_address == radio::address_number());
    } else {
      flow.home_failed(now());
    }
  } else if (at_home && state != Joining::Joined) {
    at_home = false;
    Serial.println("WiFi: lost");
    flow.network_lost(now());
  } else if (only_clock && !at_home && state == Joining::Joined) {
    arrive_home();
  }
}

// On battery the WiFi is off, and during sleep the clock drifts. Once a day it is corrected while the display refreshes.
static void start_clock_correction() {
  JoinRequest home;
  if (!board_clock::stale() || at_home || joining || radio::created() || level != BatteryLevel::Ok || !vault::load_home(home))
    return;
  only_clock = true;
  radio::join(home, true);
}

static void finish_clock_correction() {
  constexpr uint32_t kMostWait = 8000;
  const uint32_t from = millis();
  while (only_clock && board_clock::stale() && radio::state() != Joining::Failed && millis() - from < kMostWait) {
    watch_network();
    delay(50);
  }
  if (!only_clock)
    return;
  Serial.printf("clock %s, waited %u ms\n", board_clock::stale() ? "NOT corrected" : "corrected", unsigned(millis() - from));
  stop_network();
}

// ---- Phone ----

static void answer_phone() {
  if (web::touched())
    flow.activity(now());
  web::Request request;
  while (web::next(request)) {
    switch (request) {
    case web::Request::Settings: use_settings(web::settings()); break;
    case web::Request::SetupHome:
      if (flow.state().configured)
        break; // asked twice
      [[fallthrough]];
    case web::Request::NewHome:
      vault::save_home(web::home());
      arrive_home();
      joining = false;
      close_own_at = now() + 3;
      flow.setup_done(true, now());
      break;
    case web::Request::SetupWithout:
      vault::forget_home();
      joining = at_home = false;
      if (!radio::created())
        delay(300); // the phone is on the home WiFi: the answer must leave
      radio::leave_home();
      if (!radio::created())
        create_network();
      flow.setup_done(false, now());
      break;
    case web::Request::Redraw: flow.photo_chosen(now()); break;
    case web::Request::Show:
      web::chosen_photo(choice);
      flow.state().shown == Screen::Connect ? change_behind(false) : flow.photo_chosen(now());
      break;
    case web::Request::Next: flow.state().shown == Screen::Connect ? change_behind(true) : receive(Gesture::Short); break;
    case web::Request::Added:
      card_photos = -1;
      usage_known = false;
      if (settings.source != Source::Internal) // there the phone says when they have all arrived, with Show
        flow.photos_added(now());
      break;
    case web::Request::Changed:
      card_photos = -1;
      picture_known = usage_known = false;
      break;
    case web::Request::Done: flow.close_requested(now()); break;
    default: break;
    }
  }
}

// To load it again.
static PhotoPosition on_display() {
  PhotoPosition at;
  at.round = position.round;
  strlcpy(at.path, shown.first, sizeof(at.path));
  at.partner = *shown.second ? Library::fingerprint(shown.second) : 0;
  return at;
}

static int home_bars() { // as in the status bar
  return at_home && (usb || !only_clock) ? wifi_bars(radio::dbm()) : (flow.link() == Link::HotspotHomeLost ? 0 : -1);
}

static void tell_phone() {
  static unsigned used = 0, total = 0;
  if (!radio::created() && !at_home)
    return;
  if (!std::exchange(usage_known, true))
    internal::usage(used, total);
  WebStatus status;
  status.mode = flow.state().configured ? WebStatus::Mode::Ready : WebStatus::Mode::Setup;
  status.shown = flow.state().shown;
  status.refreshing = flow.busy() || choosing;
  status.names = radio::names();
  status.version = kVersion;
  status.panel = &panel;
  status.features = kFeatures;
  const uint32_t left = flow.next_change(now());
  status.next_change = usb && left != kNever ? board_clock::minute_of_day(left) : -1;
  status.has_battery = HAS_BATTERY;
  status.battery = charge.percent;
  status.millivolts = charge.millivolts;
  status.usb = usb;
  status.clock = board_clock::known();
  JoinRequest home;
  if (flow.state().home_wifi && vault::load_home(home))
    strlcpy(status.home, home.network, sizeof(status.home));
  status.bars = std::max(home_bars(), 0);
  status.home_lost = flow.link() == Link::HotspotHomeLost;
  static uint32_t picture = 0, look = 0;
  if (!std::exchange(picture_known, true))
    picture = internal::photo_tag(look);
  status.picture = picture;
  status.look = look;
  status.prepared = Library::prepared(shown.first);
  status.paths = shown;
  status.labels = labels;
  status.card = card_in;
  status.photos = card_photos;
  status.memory_used = used;
  status.memory_total = total;
  status.problem = trouble;
  web::publish(status, settings, on_display());
}

// What goes on also while the display refreshes.
static void stay_in_touch() {
  static uint32_t told_at = UINT32_MAX;
  flow.clock(board_clock::minute_of_day());
  receive_gestures();
  watch_network();
  answer_phone();
  if (now() != told_at) {
    told_at = now();
    tell_phone();
  }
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
    stay_in_touch();
    test::run(flow, settings, now()); // on battery there is no other moment: then it sleeps
    delay(10);
  }
  const bool ok = display::finish();
  if (!usb)
    finish_clock_correction(); // before deciding how long to sleep
  flow.clock(board_clock::minute_of_day());
  Serial.printf("refresh %s, waited %u ms\n", ok ? "done" : "FAILED", unsigned(millis() - from));
  receive_gestures(); // before drawn(): the frame remembers only one of those received while it was busy
  ok ? flow.drawn(now()) : flow.display_failed(now());
}

static StatusBar status_bar() {
  StatusBar status;
  status.battery = charge.percent;
  status.usb = usb;
  status.badges = flow.badges();
  status.wifi = home_bars();
  board_clock::tell(status);
  return status;
}

// After a restart the photo is ready long before the WiFi, and its status bar would have neither WiFi nor time until the next
// change. With the cable the frame joins in any case: it does it now, and waits. Only once, or without WiFi every change would.
static void wait_for_home() {
  constexpr uint32_t kMostWait = 15000;
  static bool waited = false;
  JoinRequest home;
  if (std::exchange(waited, true) || !settings.bar || !usb || at_home || joining || radio::created() || !flow.state().home_wifi || !vault::load_home(home))
    return;
  const uint32_t from = millis();
  only_clock = true; // JoinHome will find it already there
  radio::join(home, true);
  const auto hopeful = [] { return radio::state() == Joining::Trying || radio::state() == Joining::Joined; };
  while (hopeful() && !(at_home && board_clock::known()) && millis() - from < kMostWait) {
    stay_in_touch();
    delay(10);
  }
  Serial.printf("waited %u ms for the WiFi\n", unsigned(millis() - from));
}

static void look_at_card() {
#if HAS_CARD
  const card::State state = card::start(0);
  card::stop();
  card_in = state != card::State::Missing; // Busy: a photo is being read for the phone
#endif
}

// How to reach the frame. The texts must stay where they are until the screen is drawn.
static void explain_connection(ScreenContent &content) {
  static FrameNames names;
  static JoinRequest home;
  static char ip[16], url[48];
  names = radio::names();
  content.link = flow.link();
  content.network = names.network;
  content.password = radio::created() ? vault::hotspot_password() : "";
  content.address = names.address;
  if (content.link != Link::Home) {
    content.address = radio::kOwnAddress;
  } else if (at_home) {
    vault::load_home(home);
    web::new_code();
    web::code(code);
    code_address = radio::address_number();
    radio::address(ip);
    snprintf(url, sizeof(url), "http://%s/?c=%s", ip, code);
    content.url = url;
    content.code = code;
    content.home_network = home.network;
  }
  const int until = board_clock::minute_of_day(Flow::kIdleSeconds);
  if (until >= 0)
    content.until_hour = until / 60, content.until_minute = until % 60;
#if PF_CONSOLE
  Serial.printf("connect: %s\n", *content.url ? content.url : content.network);
#endif
}

// It is no longer on the display.
static void forget_code() {
  code[0] = 0;
  web::use_code("");
}

static void show_screen(Screen screen) {
  ScreenContent content;
  forget_code();
  if (screen == Screen::Welcome || screen == Screen::Connect || screen == Screen::NoPhotos) {
    look_at_card();
    explain_connection(content);
  }
  content.status = status_bar();
  content.problem = flow.state().problem;
  content.card = screen == Screen::NoPhotos ? settings.source == Source::Card : HAS_CARD; // photos could be copied there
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

// Loads a photo into the frame, from the card or from the internal memory: the one after photo.position, that one or, if it
// cannot be opened, the next one. Only: nothing else. If it returns false, problem says why, or None when there are no photos.
enum class Which : uint8_t { Next, Same, Only };
static bool open_photo(Which which, Opened &photo, Problem &problem) {
  PhotoPosition &reached = photo.position;
  bool next = which == Which::Next;
  constexpr int kMostFaults = 3;
  const Source source = settings.source;
  const bool from_card = source == Source::Card;
  Library library(library_config(settings, panel, store::folder(source), kConvertsPhotos ? test::convert(convert) : nullptr, kPhotoLimits));
  attempt.position = reached;
  for (int faults = 0; faults < kMostFaults; faults++) {
    feedLoopWDT();
    const uint32_t from = millis();
    const card::State state = store::start(source);
    if (from_card)
      card_in = state != card::State::Missing;
    if (state != card::State::Ready) {
      problem = !from_card ? Problem::Internal : state == card::State::Missing ? Problem::CardMissing : Problem::CardUnreadable;
      return false;
    }
    attempt.mark = kAttempt;
    Library::Result result = Library::Result::Shown;
    if (next || (library.load(attempt.position, frame) != Status::Ok && which != Which::Only))
      result = library.next(attempt.position, frame), card_photos = !from_card || result == Library::Result::Failed ? -1 : int(library.photos());
    else if (library.outcome().status != Status::Ok)
      result = Library::Result::NoneReadable;
    attempt.mark = 0;
    store::stop();
    const Library::Outcome &outcome = library.outcome();
    if (outcome.converted && from_card)
      card_full = !outcome.saved;
    Serial.printf("photo \"%s\"%s: result %d, %s%s%s, %u ms\n", attempt.position.path, outcome.pair ? " in a pair" : "",
                  int(result), to_string(outcome.status),
                  outcome.known ? ", known" : "", outcome.converted ? (outcome.saved ? ", converted" : ", converted, NOT saved") : "",
                  unsigned(millis() - from));
    if (result != Library::Result::Failed) {
      reached = attempt.position;
      photo.paths = outcome.paths;
      photo.labels = outcome.labels;
      problem = result == Library::Result::NoneReadable ? Problem::PhotosUnreadable : Problem::None;
      return result == Library::Result::Shown;
    }
    // Sometimes a good card stops answering, and a restart is enough. The same photo is tried once more, then the one after
    // it: that part of the card may be faulty.
    next = which != Which::Only && (faults > 0 || (next && attempt.position == reached));
  }
  problem = from_card ? Problem::CardUnreadable : Problem::Internal;
  return false;
}

// While the display refreshes: if the next photo has to be converted, it is done now, and its copy on the card will be ready.
// Only the copy remains: if the settings or the photos change in the meantime, it is not used. In the internal memory there are
// no copies.
static void prepare_next() {
  if (!kConvertsPhotos || settings.source != Source::Card || card_full || (level != BatteryLevel::Ok && !usb))
    return;
  Serial.println("preparing the next one");
  static Opened next; // too large for the stack
  Problem problem;
  next.position = position;
  open_photo(Which::Next, next, problem); // if it fails, people will know when it is its turn
}

// Loads into the frame the next photo, the one that people chose, or again the one on the display.
static bool pick_photo(bool next, Opened &photo) {
  const bool chose = *choice;
  photo.sent = chose && settings.source == Source::Internal;
  photo.chosen = chose || (!next && !skip && strcmp(shown.first, position.path));
  if (photo.chosen) {
    photo.position = on_display();
    if (chose) {
      strlcpy(photo.position.path, choice, sizeof(photo.position.path));
      photo.position.partner = 0;
      choice[0] = 0;
    }
    if (open_photo(Which::Only, photo, trouble))
      return true;
    photo.chosen = photo.sent = false; // it was deleted, or it cannot be opened
  }
  photo.position = position;
  const bool found = open_photo(next || skip || *shown.first == 0 || strcmp(shown.first, position.path) ? Which::Next : Which::Same, photo, trouble);
  if (!found && trouble == Problem::PhotosUnreadable)
    position = photo.position; // the next time it goes on from there
  return found;
}

static Opened opened; // the last one picked

// The display shows how to connect: the phone sees the other photo, and the display will show it later.
static void change_behind(bool next) {
  choosing = true;
  tell_phone();
  if (pick_photo(next, opened)) {
    flow.source_ok();
    keep(opened);
  }
  choosing = false;
  tell_phone();
}

// What people want to see over the photo.
static PhotoOverlay photo_overlay(const PhotoLabels &texts) {
  PhotoOverlay overlay;
  overlay.bar = settings.bar;
  overlay.bar_size = settings.bar_size;
  overlay.bar_at_bottom = settings.bar_at_bottom;
  overlay.status = status_bar();
  if (!settings.icons && !settings.bar)
    overlay.status.badges = 0;
  overlay.pair = !texts.second.empty();
  overlay.labels = shown_labels(settings, texts);
  overlay.place = settings.place;
  return overlay;
}

static void show_photo(bool next) {
  if (settings.source == Source::Internal && *shown.first)
    next = false; // there are no others
  const bool opens = next || *choice || !internal::read_photo(panel, look_of(settings, panel), frame);
  if (opens) {
    if (!pick_photo(next, opened)) {
      Serial.printf("no photo: %s\n", trouble == Problem::None ? "the folder is empty" : problem_code(trouble));
      flow.photo_failed(trouble, now());
      return;
    }
    flow.source_ok();
  }
  // Texts and icons are drawn on a second frame: the copy must be clean, and saving it takes three seconds. They are spent
  // during the refresh.
  wait_for_home();
  const PhotoOverlay overlay = photo_overlay(opens ? opened.labels : labels);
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
  forget_code();
  start_clock_correction();
  if (opens) {
    keep(opened);
    prepare_next();
  }
  finish_refresh();
}

// ---- Commands ----

static void sleep_now() {
  // The answer of the LED, or a press that has just started, come first.
  while (!controls::idle())
    delay(10);
  finish_clock_correction();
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
  case Command::SignalOk:
  case Command::SignalFailure:
    pulsing = false; // this is the answer
    return controls::signal(command == Command::SignalOk ? Signal::Ok : Signal::Failure);
  case Command::Sleep: return sleep_now();
  case Command::JoinHome: return join_home();
  case Command::StartHotspot: return create_network();
  case Command::StopNetwork: return stop_network();
  case Command::FactoryReset:
    Serial.println("full reset");
    stop_network();
    internal::erase();
    vault::erase();
    esp_restart();
  default: break;
  }
  changed = true;
  tell_phone(); // it may take a while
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
  if (!joining && std::exchange(pulsing, false))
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
  board_clock::start(settings.time_zone);
  using controls::Held;
  controls::start(settings.led, wake == rest::Wake::Button ? Held::Woke : (rest::button_stuck() ? Held::Stuck : Held::No));
  const uint32_t lit = millis();

  SavedState state;
  state.position.round = esp_random();
  if (load_state(internal::kState, state))
    saved = state;
  position = state.position;
  shown = state.shown;
  labels = state.labels;
  strlcpy(code, state.code, sizeof(code)); // it may still be on the display
  code_address = state.address;
  web::use_code(code);
  if (wake == rest::Wake::Fault && attempt.mark == kAttempt) {
    attempt.position.path[PhotoPosition::kMostPath - 1] = 0;
    position = attempt.position;
    skip = true;
  }
  attempt.mark = 0;
  usb = usb_plugged();
  read_battery(state.flow.shown == Screen::Battery);
  Serial.printf("\n%s; memory %s, settings %d, from %u to %u ms; USB %d; battery %d%%, %d mV; last photo \"%s\"%s\n", rest::name(wake),
                ready ? "ready" : "FAULTY", int(file), unsigned(from), unsigned(lit), usb, charge.percent, charge.millivolts, position.path,
                skip ? ", skipped: it crashed the board" : "");
  Serial.printf("== frame: %s, ready ==\n", panel.name);

  flow = Flow(state.flow, timing_of(settings));
  flow.clock(board_clock::minute_of_day());
  flow.boot(boot_cause(wake, state.working), level, usb, now());
  if (wake == rest::Wake::Released)
    flow.gesture(Gesture::None, now());
}

void loop() {
  static uint32_t second = 0;
  stay_in_touch();
  if (now() != second) {
    second = now();
    check_usb();
    if (second % 60 == 0)
      check_battery();
    // Someone may insert it, in particular during the setup, while the page is open.
    if (second % (flow.state().shown == Screen::Welcome ? 5 : 20) == 0 && !card_in && (at_home || radio::created()))
      look_at_card();
    flow.tick(second);
  }
  run_commands();
  test::run(flow, settings, now());
  delay(10);
}
