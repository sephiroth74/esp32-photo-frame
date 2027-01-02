// The pages of the frame and the requests behind them, described in docs/API.md. The phone is answered from a task of its own,
// also while a photo is being converted. What changes the frame is done by the main task, which takes it with next().
#pragma once
#include "photoframe/web_api.h"

namespace web {

void start(); // the radio must be on, and publish() already called
void stop();

enum class Request : uint8_t {
  None,
  Settings,     // settings() has new values
  SetupHome,    // setup finished: home() is the WiFi to use
  SetupWithout, // or none is
  NewHome,      // the frame has already moved to another WiFi: home()
  Redraw, // the current photo, with the settings as they are now
  Show,   // chosen_photo()
  Next,
  Added,   // there are new photos
  Changed, // some were deleted, or the one on the display was adjusted
  Drive,   // people signed in to Google Drive or out of it, or chose another folder: drive::link()
  Check,   // whether there are new photos on Google Drive
  Done,
};
bool next(Request &request);
pf::Settings settings();
pf::JoinRequest home();
void chosen_photo(char (&path)[pf::PhotoPosition::kMostPath]);

// What the pages can know. To be repeated when something changes. position: of the photo on the display.
void publish(const pf::WebStatus &status, const pf::Settings &settings, const pf::PhotoPosition &position);
// Someone touched the page since the last time this was asked.
bool touched();
// Another network is being tried: the radio is busy with that.
bool trying();

void new_code();
void use_code(const char *code); // it is still on the display
void code(char (&text)[pf::Access::kCodeSize]);

} // namespace web
