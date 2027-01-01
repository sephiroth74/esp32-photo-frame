// The messages between the frame and its pages, in JSON. Described in docs/API.md.
#pragma once
#include "photoframe/access.h"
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
  bool has_battery = false;    // the board can measure it
  bool usb = false;
  bool clock = false;          // the time is known
  char home[kMostNetwork] = ""; // home WiFi; empty = used without
  int bars = 0;
  bool home_lost = false;
  bool card = false;           // inserted, as far as is known
  int photos = -1;             // found there the last time, in the chosen folder
  PhotoLabels labels;          // of the current photo, and of the other one if it is a pair
  uint32_t picture = 0;        // changes with the picture that `GET photo` gives; 0 = there is none
  uint32_t look = 0;           // look_of() the settings it was made with
  bool prepared = false;       // the photo is a .pfr1 file
  uint32_t memory_used = 0, memory_total = 0; // KB, of the internal one
  Problem problem = Problem::None;
};
bool write_status(const WebStatus &status, const Settings &settings, Buffer<char> &json);

struct FoundNetwork {
  char name[kMostNetwork];
  int8_t dbm;
  bool open; // without a password
};
// Puts the strongest first, and removes those without a name and the repeated ones. Returns how many remain.
int tidy_networks(FoundNetwork *networks, int count);
bool write_networks(const FoundNetwork *networks, int count, Buffer<char> &json);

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
