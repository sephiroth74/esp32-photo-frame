#include "photoframe/flow.h"

namespace pf {

// --- Button ---

void Button::press(uint32_t now_ms) {
  if (pressed_)
    return;
  pressed_ = true;
  fired_ = false;
  since_ = now_ms;
}

Gesture Button::release(uint32_t now_ms) {
  if (!pressed_)
    return Gesture::None;
  pressed_ = false;
  const uint32_t held = now_ms - since_;
  if (fired_ || held < kDebounceMs)
    return Gesture::None;
  if (held < kLongPressMs)
    return Gesture::Short;
  if (held < kCancelPressMs)
    return Gesture::Long;
  return held >= kResetPressMs ? Gesture::Reset : Gesture::None;
}

Gesture Button::poll(uint32_t now_ms) {
  if (!pressed_ || fired_ || now_ms - since_ < kResetPressMs)
    return Gesture::None;
  fired_ = true;
  return Gesture::Reset;
}

Led Button::led(uint32_t now_ms) const {
  if (!pressed_)
    return Led::Off;
  const uint32_t held = now_ms - since_;
  if (held >= kResetPressMs)
    return Led::Red;
  if (held >= kCancelPressMs)
    return Led::RedBlink;
  if (held >= kLongPressMs)
    return Led::Blue;
  return held < kFlashMs ? Led::White : Led::Off;
}

// --- Timing ---

const char *problem_code(Problem problem) {
  static const char *const codes[] = {"", "SD-01", "SD-02", "IMG-01", "NET-01", "DRV-01", "DRV-02", "SYS-01"};
  return codes[uint8_t(problem)];
}

static bool in_night(const FlowConfig &c, int minute) {
  if (!c.night || c.night_start == c.night_end)
    return false;
  if (c.night_start < c.night_end)
    return minute >= c.night_start && minute < c.night_end;
  return minute >= c.night_start || minute < c.night_end;
}

uint32_t seconds_to_next_photo(const FlowConfig &config, int minute_of_day) {
  constexpr uint32_t kDay = 24 * 60;
  if (!config.by_itself)
    return kNever;
  if (minute_of_day < 0)
    return config.interval_s;
  const uint32_t landing = (minute_of_day + config.interval_s / 60) % kDay;
  if (!in_night(config, landing))
    return config.interval_s;
  return config.interval_s + (config.night_end + kDay - landing) % kDay * 60;
}

uint32_t seconds_to_new_day(const FlowConfig &config, int minute_of_day, bool drawn) {
  constexpr int kDay = 24 * 60;
  if (!config.daily || minute_of_day < 0)
    return kNever;
  const int at = in_night(config, 0) ? config.night_end : 2; // not right at midnight: the clock may be a few seconds late
  return uint32_t(at - minute_of_day + (drawn || at <= minute_of_day ? kDay : 0)) * 60;
}

// --- Battery ---

BatteryLevel battery_level(const Charge &charge, bool was_empty) {
  constexpr int kSurelyFine = 3850; // millivolts. A sensor that has just been powered may still say 0%
  const int percent = was_empty ? 10 : 5, millivolts = was_empty ? 3600 : 3450;
  if (charge.percent < 0 || charge.millivolts >= kSurelyFine)
    return BatteryLevel::Ok;
  if (charge.percent < percent || charge.millivolts < millivolts)
    return BatteryLevel::Empty;
  return charge.percent <= 20 ? BatteryLevel::Low : BatteryLevel::Ok; // the icon of the status bar turns red here too
}

// --- Screens ---

void Flow::push(Command command) {
  if (count_ < kQueue)
    queue_[(head_ + count_++) % kQueue] = command;
}

bool Flow::next(Command &command) {
  if (count_ == 0)
    return false;
  command = queue_[head_];
  head_ = (head_ + 1) % kQueue;
  count_--;
  return true;
}

void Flow::draw(Screen screen, Command command) {
  drawing_ = screen;
  left_ = 0;
  worked_ = true;
  push(command);
}

void Flow::show_photo(bool next) {
  chosen_ = new_photos_ = false;
  draw(Screen::Photo, next ? Command::ShowNextPhoto : Command::ShowSamePhoto);
}

// The same photo with the new day. The next one comes when it would have come anyway.
void Flow::show_new_day(uint32_t photo_left) {
  show_photo(false);
  left_ = photo_left ? photo_left : 1;
}

// Next photo, or Welcome if the frame is not set up yet.
void Flow::change_photo() { state_.configured ? show_photo(true) : resume(); }

void Flow::show_battery() {
  session_ = false;
  draw(Screen::Battery, Command::DrawBattery);
}

void Flow::stop_network() {
  if (network_)
    push(Command::StopNetwork);
  network_ = false;
}

uint8_t Flow::badges() const {
  uint8_t badges = battery_ == BatteryLevel::Low && !usb_ ? kBadgeBattery : 0;
  if (state_.failures >= kFailuresBeforeBadge) {
    switch (state_.failing) {
    case Problem::Network: badges |= kBadgeWifi; break;
    case Problem::DriveLogin:
    case Problem::DriveUnreachable: badges |= kBadgeDrive; break;
    default: badges |= kBadgeCard; break;
    }
  }
  return badges;
}

// Makes the frame reachable and then draws screen, which shows how to connect.
void Flow::open_connection(Screen screen) {
  waiting_ = screen;
  session_ = true;
  if (!network_) {
    if (state_.home_wifi) {
      joining_ = true;
      push(Command::JoinHome);
      return;
    }
    link_ = Link::Hotspot;
    network_ = true;
    push(Command::StartHotspot);
  }
  draw_waiting();
}

void Flow::draw_waiting() {
  const Screen screen = waiting_;
  waiting_ = Screen::None;
  if (screen == state_.shown && link_ == state_.shown_link && !new_address_) {
    push(Command::SignalOk); // what is on the display is still valid
    return;
  }
  new_address_ = false;
  switch (screen) {
  case Screen::Welcome: draw(screen, Command::DrawWelcome); break;
  case Screen::Connect: draw(screen, Command::DrawConnect); break;
  case Screen::NoPhotos: draw(screen, Command::DrawNoPhotos); break;
  default: break;
  }
}

void Flow::home_joined(uint32_t now_s, bool same_address) {
  joining_ = false;
  network_ = true;
  link_ = Link::Home;
  new_address_ = !same_address;
  last_activity_ = now_s;
  waiting_ == Screen::None ? proceed(now_s) : draw_waiting();
}

void Flow::home_failed(uint32_t now_s) {
  joining_ = false;
  last_activity_ = now_s;
  if (waiting_ == Screen::None) { // background attempt while on USB power
    retry_join_at_ = now_s + kJoinRetrySeconds;
    proceed(now_s);
    return;
  }
  link_ = Link::HotspotHomeLost;
  network_ = true;
  push(Command::StartHotspot);
  draw_waiting();
}

void Flow::network_lost(uint32_t now_s) {
  network_ = false;
  retry_join_at_ = now_s;
  const bool guiding = state_.shown == Screen::Connect || state_.shown == Screen::NoPhotos;
  if (session_ && guiding && !occupied()) // someone is following the instructions on the display: they must stay true
    open_connection(state_.shown);
  else
    proceed(now_s);
}

void Flow::resume() {
  if (state_.configured) {
    show_photo(false);
  } else {
    new_address_ = true;
    open_connection(Screen::Welcome);
  }
}

// Closes Connect and goes back to the photos; if some arrived in the meantime, shows one of those.
void Flow::close_connection() {
  session_ = false;
  if (!usb_)
    stop_network(); // before the refresh, which takes long
  show_photo(new_photos_);
}

void Flow::finish_setup() {
  new_address_ = true;
  moving_ ? open_connection(Screen::Connect) : show_photo(false);
}

uint32_t Flow::next_change(uint32_t now_s) const {
  const uint32_t passed = now_s - photo_since_;
  return photo_wait_ == kNever ? kNever : (passed < photo_wait_ ? photo_wait_ - passed : 0);
}

uint32_t Flow::next_day(uint32_t now_s) const {
  const uint32_t passed = now_s - day_since_;
  return state_.shown != Screen::Photo || day_wait_ == kNever ? kNever : (passed < day_wait_ ? day_wait_ - passed : 0);
}

// --- Events ---

void Flow::boot(Boot cause, BatteryLevel battery, bool usb, uint32_t now_s) {
  battery_ = battery;
  usb_ = usb;
  asleep_ = false;
  worked_ = same_wait_ = false;
  last_activity_ = photo_since_ = day_since_ = retry_join_at_ = now_s;
  photo_wait_ = seconds_to_next_photo(config_, minute_of_day_);
  day_wait_ = seconds_to_new_day(config_, minute_of_day_, false);
  awaiting_gesture_ = cause == Boot::Button; // the gesture is known only when the button is released
  asked_ = false;
  if (cause == Boot::Crash && ++state_.crashes >= kCrashesBeforeProblem) {
    // It tries to say so once; if that hangs too, just one attempt per hour, to save the battery.
    const bool told = state_.shown == Screen::Problem && state_.problem == Problem::Internal;
    if (state_.crashes == kCrashesBeforeProblem && !told) {
      state_.problem = Problem::Internal;
      draw(Screen::Problem, Command::DrawProblem);
    } else {
      photo_wait_ = kProblemRetrySeconds;
      sleep(kProblemRetrySeconds);
    }
    return;
  }
  if (flat() && (state_.shown != Screen::Battery || cause == Boot::PowerOn))
    show_battery();
  else if (flat() || cause == Boot::Button)
    settle(now_s);
  else if (cause == Boot::Timer && state_.shown == Screen::Photo && state_.photo_left && config_.daily)
    show_new_day(state_.photo_left);
  else if (cause == Boot::Timer && (state_.shown == Screen::Photo || state_.shown == Screen::Problem || state_.shown == Screen::NoPhotos))
    change_photo();
  else
    resume();
}

void Flow::configure(const FlowConfig &config, uint32_t now_s) {
  config_ = config;
  photo_since_ = day_since_ = now_s;
  photo_wait_ = seconds_to_next_photo(config_, minute_of_day_);
  day_wait_ = seconds_to_new_day(config_, minute_of_day_, false);
  same_wait_ = false;
  worked_ = true;
}

void Flow::gesture(Gesture gesture, uint32_t now_s) {
  awaiting_gesture_ = false;
  if (uploading_) {
    if (gesture != Gesture::None)
      push(Command::SignalFailure);
    return;
  }
  if (busy() || joining_) {
    if (gesture != Gesture::None && queued_ != Gesture::Reset)
      queued_ = gesture;
    if (gesture == Gesture::Reset)
      waiting_ = Screen::None; // no point in drawing Connect only to replace it
    return;
  }
  gesture == Gesture::None ? proceed(now_s) : apply(gesture, now_s);
}

void Flow::apply(Gesture gesture, uint32_t now_s) {
  if (state_.shown == Screen::ConfirmReset) {
    answer_reset(gesture, now_s);
    return;
  }
  last_activity_ = now_s;
  asked_ = true;
  if (gesture == Gesture::Reset && !flat()) { // with an empty battery there is no energy to ask or to erase
    draw(Screen::ConfirmReset, Command::DrawConfirmReset);
    return;
  }
  if (state_.shown == Screen::Battery && !flat()) {
    resume();
    return;
  }
  const bool is_short = gesture == Gesture::Short;
  switch (state_.shown) {
  case Screen::Photo:
  case Screen::Problem: is_short || !state_.configured ? change_photo() : open_connection(Screen::Connect); break;
  case Screen::Connect: close_connection(); break;
  case Screen::NoPhotos: show_photo(true); break; // if there are still none, it opens the connection again
  case Screen::Welcome: open_connection(Screen::Welcome); break;
  case Screen::Battery: // still empty
    push(Command::SignalFailure);
    settle(now_s);
    break;
  default: resume(); break;
  }
}

// Short cancels, long erases. Only a press that started when the question was already on the display counts.
void Flow::answer_reset(Gesture gesture, uint32_t now_s) {
  if (gesture == Gesture::Short) {
    resume();
  } else if (gesture == Gesture::Long && now_s - photo_since_ >= kLongPressMs / 1000) {
    count_ = 0;
    session_ = network_ = false;
    state_ = State{};
    asleep_ = true; // the frame restarts
    push(Command::FactoryReset);
  }
}

void Flow::drawn(uint32_t now_s) {
  state_.shown = drawing_;
  state_.shown_link = link_;
  state_.crashes = 0;
  asked_ = false;
  drawing_ = Screen::None;
  photo_since_ = last_activity_ = day_since_ = now_s;
  if (state_.shown == Screen::ConfirmReset)
    queued_ = Gesture::None; // pressed without having read the question
  if (state_.shown != Screen::Problem)
    state_.problem = Problem::None;
  if (state_.shown == Screen::Photo || state_.shown == Screen::NoPhotos)
    state_.has_photo = state_.shown == Screen::Photo;
  photo_wait_ = left_ ? left_ : (state_.shown == Screen::Problem ? kProblemRetrySeconds : seconds_to_next_photo(config_, minute_of_day_));
  day_wait_ = seconds_to_new_day(config_, minute_of_day_, true);
  same_wait_ = left_ > 0;
  state_.photo_left = left_ = 0;
  proceed(now_s);
}

void Flow::photo_failed(Problem problem, uint32_t now_s) {
  drawing_ = Screen::None;
  photo_since_ = now_s;
  if (problem == Problem::None) {
    if (state_.shown != Screen::NoPhotos || asked_) {
      asked_ = false;
      open_connection(Screen::NoPhotos);
      return;
    }
  } else if (state_.shown == Screen::Photo && !asked_) {
    keep_photo(problem, now_s); // nobody is waiting: the photo stays on the wall
    return;
  } else if (state_.shown == Screen::Problem && !asked_ && state_.has_photo) {
    // The message was there for an hour: the photo comes back, with the icon in the corner.
    state_.has_photo = false; // if even that one cannot be shown, it does not insist
    state_.failing = problem;
    if (state_.failures < kFailuresBeforeBadge)
      state_.failures = kFailuresBeforeBadge;
    show_photo(false);
    return;
  } else if (state_.shown != Screen::Problem || state_.problem != problem) {
    state_.problem = problem;
    draw(Screen::Problem, Command::DrawProblem);
    return;
  } else if (asked_) {
    push(Command::SignalFailure);
  }
  asked_ = false;
  proceed(now_s); // the right screen is already on the display: no useless refresh
}

void Flow::source_unreachable(Problem problem, uint32_t now_s) {
  if (state_.shown != Screen::Photo) {
    photo_failed(problem, now_s);
    return;
  }
  drawing_ = Screen::None;
  if (asked_)
    push(Command::SignalFailure);
  asked_ = false;
  keep_photo(problem, now_s);
}

void Flow::source_late(Problem problem) {
  state_.failing = problem;
  if (problem == Problem::DriveLogin && state_.failures < kFailuresBeforeBadge)
    state_.failures = kFailuresBeforeBadge; // it does not solve itself: no point in waiting
  else if (state_.failures < 255)
    state_.failures++;
}

// The photo stays on the display; after a few attempts an icon appears in the corner.
void Flow::keep_photo(Problem problem, uint32_t now_s) {
  const uint8_t before = badges();
  source_late(problem);
  photo_since_ = now_s;
  photo_wait_ = seconds_to_next_photo(config_, minute_of_day_);
  badges() != before ? show_photo(false) : proceed(now_s);
}

void Flow::display_failed(uint32_t now_s) {
  drawing_ = Screen::None;
  state_.shown = Screen::None; // what is there is no longer known
  photo_since_ = now_s;
  photo_wait_ = kProblemRetrySeconds;
  session_ = false;
  push(Command::SignalFailure);
  settle(now_s);
}

void Flow::setup_done(bool home_wifi, uint32_t now_s) {
  state_.configured = true;
  state_.home_wifi = home_wifi;
  last_activity_ = now_s;
  network_ = session_ = true;
  moving_ = home_wifi || link_ == Link::Home;
  link_ = home_wifi ? Link::Home : Link::Hotspot;
  setup_pending_ = true;
  proceed(now_s);
}

void Flow::close_requested(uint32_t now_s) {
  last_activity_ = now_s;
  closing_ = true;
  proceed(now_s);
}

void Flow::photos_added(uint32_t now_s) {
  last_activity_ = now_s;
  new_photos_ = true;
  proceed(now_s);
}

void Flow::photo_chosen(uint32_t now_s) {
  last_activity_ = now_s;
  chosen_ = true;
  proceed(now_s);
}

void Flow::upload(bool active, uint32_t now_s) {
  uploading_ = active;
  last_activity_ = now_s;
  proceed(now_s);
}

void Flow::battery(BatteryLevel level, uint32_t now_s) {
  battery_ = level;
  proceed(now_s);
}

void Flow::usb(bool connected, uint32_t now_s) {
  usb_ = connected;
  retry_join_at_ = now_s;
  proceed(now_s);
}

void Flow::tick(uint32_t now_s) {
  if (occupied())
    return;
  if (state_.shown == Screen::ConfirmReset) {
    if (now_s - photo_since_ >= kConfirmSeconds)
      resume();
    return;
  }
  if (session_ && now_s - last_activity_ >= kIdleSeconds) {
    if (state_.shown == Screen::Connect) {
      close_connection();
      return;
    }
    session_ = false;
  }
  if (usb_ && photo_wait_ != kNever && now_s - photo_since_ >= photo_wait_) {
    asked_ = false;
    if (state_.shown == Screen::Photo || state_.shown == Screen::Problem || state_.shown == Screen::NoPhotos) {
      change_photo();
      return;
    }
    if (state_.shown == Screen::None) {
      resume();
      return;
    }
  }
  if (usb_ && day_wait_ == kNever && config_.daily) { // the time has just arrived
    day_since_ = now_s;
    day_wait_ = seconds_to_new_day(config_, minute_of_day_, false);
  }
  if (usb_ && next_day(now_s) == 0 && day_first(0, next_change(now_s))) {
    asked_ = false;
    show_new_day(next_change(now_s));
    return;
  }
  settle(now_s);
}

// Resumes what was pending, starting from the most important.
void Flow::proceed(uint32_t now_s) {
  if (occupied())
    return;
  const Gesture pending = queued_;
  if (flat() && state_.shown != Screen::Battery) {
    show_battery();
  } else if (!flat() && state_.shown == Screen::Battery) {
    resume();
  } else if (state_.shown == Screen::ConfirmReset) {
    return; // everything else waits for the answer
  } else if (pending == Gesture::Reset) {
    queued_ = Gesture::None;
    apply(pending, now_s);
  } else if (setup_pending_) {
    setup_pending_ = false;
    finish_setup();
  } else if (chosen_) {
    show_photo(false);
  } else if (new_photos_ && (state_.shown == Screen::NoPhotos || state_.shown == Screen::Problem)) {
    show_photo(true);
  } else if (new_address_ && network_ && (state_.shown == Screen::NoPhotos || state_.shown == Screen::Connect)) {
    open_connection(state_.shown); // the code on the display is no longer valid
  } else if (closing_) {
    closing_ = session_ = false;
    state_.shown == Screen::Connect ? close_connection() : settle(now_s);
  } else if (pending != Gesture::None) {
    queued_ = Gesture::None;
    apply(pending, now_s);
  } else {
    settle(now_s);
  }
}

// When there is nothing else to do: on USB power it stays reachable, on battery it sleeps.
void Flow::settle(uint32_t now_s) {
  if (occupied())
    return;
  if (usb_) {
    if (!session_ && link_ == Link::HotspotHomeLost)
      stop_network(); // back to looking for the home WiFi
    if (network_ || int32_t(now_s - retry_join_at_) < 0)
      return;
    if (state_.home_wifi) {
      joining_ = true;
      push(Command::JoinHome);
    } else {
      link_ = Link::Hotspot;
      network_ = true;
      push(Command::StartHotspot);
    }
    return;
  }
  if (session_)
    return;
  stop_network();
  switch (state_.shown) {
  case Screen::Photo: {
    const auto at_least = [](uint32_t seconds) { return seconds ? seconds : 1; };
    const uint32_t photo = same_wait_ ? at_least(next_change(now_s)) : seconds_to_next_photo(config_, minute_of_day_);
    const uint32_t day = at_least(next_day(now_s));
    const bool first = day_first(day, photo);
    if (worked_)
      state_.photo_left = !first ? 0 : (photo == kNever ? kNever : photo - day);
    sleep(first ? day : photo);
    break;
  }
  case Screen::NoPhotos: sleep(seconds_to_next_photo(config_, minute_of_day_)); break;
  case Screen::Battery: sleep(kBatteryRetrySeconds); break;
  case Screen::Welcome: sleep(0); break;
  default: sleep(kProblemRetrySeconds); break;
  }
}

void Flow::sleep(uint32_t seconds) {
  sleep_seconds_ = seconds == kNever ? 0 : seconds;
  asleep_ = true;
  push(Command::Sleep);
}

} // namespace pf
