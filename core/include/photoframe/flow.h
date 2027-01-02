// Behaviour of the frame: button, screens, timing. No hardware code, so it can be tested on a computer.
// The description for people who use the frame is in docs/DEVICE_UX.md.
#pragma once
#include <cstdint>

namespace pf {

// --- Button -----------------------------------------------------------------------------------------------------

enum class Gesture : uint8_t { None, Short, Long, Reset };
enum class Led : uint8_t { Off, White, Blue, RedBlink, Red };

constexpr uint32_t kLongPressMs = 3000;
constexpr uint32_t kCancelPressMs = 10000;
constexpr uint32_t kResetPressMs = 20000;
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kFlashMs = 150; // flash that confirms the press

// Recognises gestures from how long the button is held. After a button wake-up call press() with the wake-up time.
class Button {
public:
  void press(uint32_t now_ms);
  Gesture release(uint32_t now_ms); // Short or Long; None if too short or cancelled
  Gesture poll(uint32_t now_ms);    // Reset, only once, when the 20 seconds are up: opens the confirmation screen
  Led led(uint32_t now_ms) const;
  bool pressed() const { return pressed_; }

private:
  uint32_t since_ = 0;
  bool pressed_ = false, fired_ = false;
};

// --- Screens ----------------------------------------------------------------------------------------------------

enum class Screen : uint8_t { None, Welcome, Photo, Connect, NoPhotos, Problem, Battery, ConfirmReset };

enum class Problem : uint8_t {
  None,
  CardMissing,
  CardUnreadable,
  PhotosUnreadable,
  Network,
  DriveLogin,
  DriveUnreachable,
  Internal,
};
const char *problem_code(Problem problem); // "SD-01"

enum Badge : uint8_t { kBadgeBattery = 1, kBadgeWifi = 2, kBadgeDrive = 4, kBadgeCard = 8 };

enum class BatteryLevel : uint8_t {
  Ok,
  Low,   // time to recharge: the icon appears
  Empty, // just enough to say so on the display
};

struct Charge {
  int percent = -1; // -1 = unknown
  int millivolts = 0;
};
// An unknown charge is Ok. was_empty: to start again it takes a little more than what it took to stop, otherwise the frame
// would go back and forth.
BatteryLevel battery_level(const Charge &charge, bool was_empty);

enum class Boot : uint8_t { PowerOn, Timer, Button, Crash }; // PowerOn also after RST; Crash also after a power cut

// How to reach the frame: home network, network created by the frame, or the frame's network because home is missing.
enum class Link : uint8_t { Home, Hotspot, HotspotHomeLost };

struct FlowConfig {
  bool by_itself = true; // false = the photo changes only when the button is pressed
  uint32_t interval_s = 4 * 3600;
  bool night = true;
  uint16_t night_start = 23 * 60, night_end = 7 * 60; // minutes since midnight
  bool daily = false; // the day is written over the photo: it has to be drawn again even if the photo does not change
  bool operator==(const FlowConfig &) const = default;
};

constexpr uint32_t kNever = UINT32_MAX;
// Seconds to the next photo change, or kNever; at night it waits for the morning. minute_of_day < 0 = unknown time.
uint32_t seconds_to_next_photo(const FlowConfig &config, int minute_of_day);
// Seconds to when the new day has to be drawn, or kNever: just after midnight, or at the end of the night pause. drawn: what is on
// the display was drawn now, so it already has the day of today.
uint32_t seconds_to_new_day(const FlowConfig &config, int minute_of_day, bool drawn);

// What the frame must do. The firmware runs the commands in order and answers with events.
enum class Command : uint8_t {
  ShowNextPhoto, // load and draw; then drawn(), photo_failed() or source_unreachable()
  ShowSamePhoto,
  DrawWelcome, // all of these answer with drawn()
  DrawConnect,
  DrawNoPhotos,
  DrawProblem,
  DrawBattery,
  DrawConfirmReset,
  JoinHome,     // answers home_joined() or home_failed()
  StartHotspot, // creates the frame's own network
  StopNetwork,
  SignalOk,     // blue flash: gesture accepted, but nothing changes on the display
  SignalFailure, // three red flashes: tried again and nothing changed, or not possible right now
  FactoryReset, // erase everything and restart
  Sleep,        // sleep_seconds(); 0 = until the button is pressed
};

// Must be kept during sleep and in permanent memory: after RST the sleep memory is lost.
struct FlowState {
  Screen shown = Screen::None; // what is on the display
  Problem problem = Problem::None;
  bool configured = false; // initial setup completed
  bool home_wifi = false;  // false = used without home WiFi
  uint8_t failures = 0;    // attempts in a row without reaching the source
  Problem failing = Problem::None; // why
  bool has_photo = false;          // there is a current photo to go back to
  Link shown_link = Link::Home; // network shown by the screen on the display
  uint8_t crashes = 0;          // abnormal restarts in a row without managing to draw anything
  // The frame sleeps until the new day, and this much is left to the next photo; kNever = only with the button. 0 = it sleeps
  // until the next photo.
  uint32_t photo_left = 0;
  bool operator==(const FlowState &) const = default;
};

class Flow {
public:
  using State = FlowState;

  static constexpr uint32_t kIdleSeconds = 10 * 60;
  static constexpr uint32_t kConfirmSeconds = 2 * 60; // then the full reset cancels itself
  static constexpr uint32_t kProblemRetrySeconds = 3600;
  static constexpr uint32_t kBatteryRetrySeconds = 6 * 3600;
  static constexpr uint32_t kJoinRetrySeconds = 5 * 60; // on USB power, if the home WiFi does not answer
  static constexpr uint32_t kSoonSeconds = 3600; // the new day can wait for a photo that changes so soon
  static constexpr uint8_t kFailuresBeforeBadge = 3;
  static constexpr uint8_t kCrashesBeforeProblem = 3;

  explicit Flow(const State &state = {}, const FlowConfig &config = {}) : state_(state), config_(config) {}

  // Events. now_s is a clock that never goes back. Releasing the button always calls gesture(), even with None:
  // after a wake-up, that is what allows going back to sleep.
  void boot(Boot cause, BatteryLevel battery, bool usb, uint32_t now_s);
  void gesture(Gesture gesture, uint32_t now_s);
  void drawn(uint32_t now_s);
  void photo_failed(Problem problem, uint32_t now_s); // None = there are no photos
  void source_unreachable(Problem problem, uint32_t now_s);
  void source_ok() { state_.failures = 0; }
  // The source does not respond, but there were other photos already downloaded: they go on changing. In time there is an icon.
  void source_late(Problem problem);
  void display_failed(uint32_t now_s); // the panel does not respond
  // same_address: the address is the one already on the display.
  void home_joined(uint32_t now_s, bool same_address = false);
  void home_failed(uint32_t now_s);
  void network_lost(uint32_t now_s); // the network was up and went down
  void setup_done(bool home_wifi, uint32_t now_s); // setup completed from the phone
  void close_requested(uint32_t now_s);            // "Done" from the phone
  void photos_added(uint32_t now_s);
  void photo_chosen(uint32_t now_s); // "Show now": the current photo is already the chosen one
  void activity(uint32_t now_s) { last_activity_ = now_s; }
  void upload(bool active, uint32_t now_s);
  void battery(BatteryLevel level, uint32_t now_s);
  void usb(bool connected, uint32_t now_s);
  void tick(uint32_t now_s);
  void clock(int minute_of_day) { minute_of_day_ = minute_of_day; } // call this before any other event
  void configure(const FlowConfig &config, uint32_t now_s);

  // Next command; false if there is nothing else to do for now.
  bool next(Command &command);

  const State &state() const { return state_; }
  Link link() const { return link_; }
  uint8_t badges() const;
  uint32_t sleep_seconds() const { return sleep_seconds_; }
  bool busy() const { return drawing_ != Screen::None; }
  bool pending() const { return count_ > 0; } // there are commands to run
  uint32_t next_change(uint32_t now_s) const; // seconds, if the frame stays awake; or kNever

private:
  void push(Command command);
  void draw(Screen screen, Command command);
  void show_photo(bool next);
  void show_new_day(uint32_t photo_left);
  void open_connection(Screen screen);
  void draw_waiting();
  void close_connection();
  void keep_photo(Problem problem, uint32_t now_s);
  void finish_setup();
  void change_photo();
  void show_battery();
  void stop_network();
  void resume();
  void proceed(uint32_t now_s);
  void apply(Gesture gesture, uint32_t now_s);
  void answer_reset(Gesture gesture, uint32_t now_s);
  void settle(uint32_t now_s);
  void sleep(uint32_t seconds);
  uint32_t next_day(uint32_t now_s) const;
  // The new day comes first, and not just before the next photo.
  static bool day_first(uint32_t day, uint32_t photo) { return day < photo && photo - day > kSoonSeconds; }
  bool flat() const { return battery_ == BatteryLevel::Empty && !usb_; }
  bool occupied() const { return asleep_ || busy() || joining_ || uploading_ || awaiting_gesture_; }

  State state_;
  FlowConfig config_;
  BatteryLevel battery_ = BatteryLevel::Ok;
  bool usb_ = false, uploading_ = false, network_ = false, joining_ = false;
  Screen drawing_ = Screen::None; // refresh in progress
  Screen waiting_ = Screen::None; // screen to open when the network answers
  Gesture queued_ = Gesture::None;
  Link link_ = Link::Home;
  int minute_of_day_ = -1;
  uint32_t last_activity_ = 0, photo_since_ = 0, photo_wait_ = 0, sleep_seconds_ = 0, retry_join_at_ = 0;
  uint32_t day_since_ = 0, day_wait_ = kNever;
  uint32_t left_ = 0;       // to the next photo, while the same one is drawn for the new day
  bool same_wait_ = false;  // what is on the display was drawn for the new day: the next photo does not start waiting again
  bool worked_ = false;     // something was drawn, or tried, since the start: otherwise it goes back to sleep as it was planned
  bool asleep_ = false;
  bool asked_ = false;      // the last action comes from a gesture: whoever made it expects an answer
  bool new_address_ = false;
  bool session_ = false;    // someone is using the frame from the phone: no sleep until they are done
  bool awaiting_gesture_ = false; // woken by the button, which is still held
  // Requests that arrived while the frame was busy.
  bool new_photos_ = false, chosen_ = false, closing_ = false, setup_pending_ = false;
  bool moving_ = false; // the phone has to change network: the display explains how

  static constexpr int kQueue = 8;
  Command queue_[kQueue] = {};
  uint8_t head_ = 0, count_ = 0;
};

} // namespace pf
