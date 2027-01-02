// The messages between the frame and its pages, in JSON. Described in docs/API.md.
#pragma once
#include "photoframe/access.h"
#include "photoframe/drive.h"
#include "photoframe/settings.h"

namespace pf {

constexpr size_t kMostNetwork = 33, kMostPassword = 65; // also the zero at the end

// Signal as the three bars of the icon.
int wifi_bars(int dbm);

struct WebStatus {
  enum class Mode : uint8_t {
    Setup, // first start: the pages ask for the WiFi
    Code,  // who asks has not entered the code: nothing else is written
    Ready,
  };
  Mode mode = Mode::Ready;
  Screen shown = Screen::None; // on the display
  bool refreshing = false;     // the display is changing
  FrameNames names = {};
  const char *version = "";
  const Panel *panel = nullptr;
  Features features;
  int next_change = -1;        // minutes since midnight; -1 = unknown, or only with the button
  int battery = -1;            // percentage; -1 = the sensor does not respond
  int millivolts = 0;          // the same, only for WebDetails
  bool has_battery = false;    // the board can measure it
  bool usb = false;
  bool clock = false;          // the time is known
  char home[kMostNetwork] = ""; // home WiFi; empty = used without
  int bars = 0;
  bool home_lost = false;
  bool card = false;           // inserted, as far as is known
  int photos = -1;             // found there the last time, in the chosen folder
  PhotoPaths paths;            // of the current photo, and of the other one if it is a pair
  PhotoLabels labels;          // the same
  uint32_t picture = 0;        // changes with the picture that `GET photo` gives; 0 = there is none
  uint32_t look = 0;           // look_of() the settings it was made with
  bool prepared = false;       // the photo is a .pfr1 file
  uint32_t memory_used = 0, memory_total = 0; // KB, of the internal one
  Problem problem = Problem::None;
  DriveLink drive;
  int drive_photos = -1;     // in the folder, the last time the frame asked Google; -1 = not yet
  int drive_ready = -1;      // those already downloaded; -1 = unknown
  int64_t drive_checked = 0; // when Google was asked, in seconds since 1970; 0 = unknown
  Weather weather;           // of today, as it is written on the display
  bool drive_checking = false; // people asked whether there are new photos, and the frame has not finished looking
};
bool write_status(const WebStatus &status, const Settings &settings, Buffer<char> &json);

// What helps whoever assists with a frame. Sizes in KB, 0 = there is none.
struct WebDetails {
  const char *board = "", *chip = "", *version = "", *build = "", *system = "", *language = "";
  char id[18] = "", address[16] = "";
  int revision = 0, cores = 0, mhz = 0, celsius = 0; // revision: 2 = 0.2, 101 = 1.1
  uint32_t ram = 0, ram_free = 0, ram_least = 0, psram = 0, psram_free = 0; // least: the lowest since it started
  uint32_t flash = 0, program = 0, program_room = 0;
  bool card = false;
  const char *card_type = "", *card_format = "", *card_bus = "";
  uint64_t card_size = 0, card_free = 0;
  int card_khz = 0;
  int dbm = 0, channel = 0; // 0 = not on a WiFi
  int millivolts = 0;       // of the battery
  uint32_t running = 0;     // seconds since it started
  const char *started = ""; // power, restart, timer, button, crash, hang, voltage
  uint32_t by_itself = 0, by_button = 0, faults = 0; // how many times it woke up, and restarted because of a fault
};
bool write_details(const WebDetails &details, Buffer<char> &json);

struct FoundNetwork {
  char name[kMostNetwork];
  int8_t dbm;
  bool open; // without a password
};
// Puts the strongest first, and removes those without a name and the repeated ones. Returns how many remain.
int tidy_networks(FoundNetwork *networks, int count);
bool write_networks(const FoundNetwork *networks, int count, Buffer<char> &json);

// The list of the photos, one at a time: there may be thousands.
class PhotoListWriter {
public:
  ~PhotoListWriter() { release(text_); }
  void add(const ListedPhoto &photo);
  static void add(void *self, const ListedPhoto &photo) { static_cast<PhotoListWriter *>(self)->add(photo); }
  bool finish(); // false if memory ran out
  const char *text() const { return text_; }
  size_t length() const { return length_; }

private:
  void put(const char *text, size_t length);
  char *text_ = nullptr;
  size_t length_ = 0, room_ = 0;
  bool full_ = false;
};

// What people adjusted for one photo. Only the values that are there change; null = like all the others. The photo it was put
// together with is only written.
struct OwnResult {
  bool readable = false;
  bool ok = false; // and every value is possible
};
OwnResult read_own(const char *json, size_t length, PhotoOwn &own);
bool write_own(const PhotoOwn &own, Buffer<char> &json);
// Calls use() for every path in {"photos":["2025/sea.jpg"]}. false if it cannot be read.
bool read_paths(const char *json, size_t length, void *to, void (*use)(void *to, const char *path));

bool write_text(const char *name, const char *value, Buffer<char> &json); // {"path":"2025/sea.jpg"}
bool write_sizes(const Size *sizes, int count, Buffer<char> &json); // [[4000,3000],null]; null = it cannot be opened
bool write_folders(const FolderName *names, int count, Buffer<char> &json);

enum class Joining : uint8_t { No, Trying, Joined, WrongPassword, TooFar, Failed };
bool write_joining(Joining state, const char *network, Buffer<char> &json);

struct JoinRequest {
  char network[kMostNetwork] = "";
  char password[kMostPassword] = ""; // empty = open network
};
// false if it is not JSON, or if no network can have that name or password.
bool read_join(const char *json, size_t length, JoinRequest &request);

// Single values of a request. The output does not change if the value is missing or of another kind.
bool read_flag(const char *json, size_t length, const char *name, bool &value);
bool read_number(const char *json, size_t length, const char *name, int64_t &value);
bool read_text(const char *json, size_t length, const char *name, char *value, size_t size);

} // namespace pf
