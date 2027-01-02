// The screens of the frame, drawn by the same code on the board and in the simulator.
#pragma once
#include "photoframe/canvas.h"
#include "photoframe/flow.h"
#include "photoframe/label.h"
#include "photoframe/weather.h"

namespace pf {

// The bar at the top. It describes the moment when the screen is drawn.
struct StatusBar {
  Date date; // month 0 = clock not set yet
  int hour = 0, minute = 0;
  int wifi = -1;    // bars from 1 to 3; 0 = home WiFi unreachable; -1 = not configured or off
  int battery = -1; // percentage; -1 = unknown
  bool usb = false;
  uint8_t badges = 0; // other current problems, combination of Badge
};

struct ScreenContent {
  StatusBar status;
  const char *locale = nullptr;    // nullptr = the only language in the firmware
  const char *button = "NEXT";     // name printed on the button
  Link link = Link::Home;          // for Connect and NoPhotos
  const char *network = "";        // network created by the frame
  const char *password = "";
  const char *url = "";            // address with the code, goes into the QR
  const char *address = "";        // address to read: photoframe.local, or 192.0.2.1 on the frame's network
  const char *home_network = "";   // home WiFi the frame is connected to
  const char *code = "";           // six digits
  int until_hour = -1, until_minute = 0; // closing time; -1 = clock not set yet
  int minutes = Flow::kIdleSeconds / 60;
  bool card = true;                // the frame has an SD slot
  bool drive = false;              // its photos come from Google Drive
  bool converts = true;            // the frame can convert photos; otherwise it only shows .pfr1 files
  Problem problem = Problem::Internal;
};

// Draws a screen (not Photo) on an existing frame. Returns false if something does not fit.
bool draw_screen(Screen screen, const ScreenContent &content, const Panel &panel, uint8_t rotation, Frame &frame);

// Icons in the bottom right corner of the photo, above what takes its last rows. badges = combination of Badge. Returns the
// width used.
int draw_badges(uint8_t badges, const Panel &panel, uint8_t rotation, Frame &frame, int above = 0);

// Texts over the photo. They are settings: by default there is only draw_badges().
struct PhotoOverlay {
  const char *locale = nullptr;
  Bar bar = Bar::None;
  BarSize bar_size = BarSize::Normal;
  bool bar_at_bottom = false;
  StatusBar status; // the status bar already contains the problem icons
  Weather weather;  // for the bar with the day, which also needs the date of status
  bool prepared = false; // a .pfr1 file, made for the whole screen: the bar with the day covers it, instead of having its own room
  bool pair = false;  // two photos: each one has its texts in its half
  PhotoLabels labels; // what is empty is not written
  LabelPlace place = LabelPlace::BottomLeft;
  bool empty() const { return bar == Bar::None && !status.badges && labels == PhotoLabels{}; }
};
bool draw_photo_overlay(const PhotoOverlay &overlay, const Panel &panel, uint8_t rotation, Frame &frame);

// Content of the QR code to join a WiFi network.
void wifi_qr(const char *network, const char *password, char *out, size_t size);

} // namespace pf
