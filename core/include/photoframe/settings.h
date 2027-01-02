// What people choose from the phone or the apps. It is kept in a JSON file in the memory of the frame, and the web
// interface and the apps send and receive the same JSON. Described in docs/SETTINGS.md.
//
// WiFi passwords and the Google sign-in are not here, so this file can be copied and shared.
#pragma once
#include "photoframe/flow.h"
#include "photoframe/library.h"
#include "photoframe/weather.h"

namespace pf {

// Internal: one photo sent from the phone, or two that share the screen. They stay until others take their place.
enum class Source : uint8_t { Card, Internal, Drive };
constexpr int kSourceCount = 3;

// What this frame has. It limits what can be chosen.
struct Features {
  bool card = false;     // SD slot
  bool internal = false; // memory for the photos sent from the phone
  bool drive = false;
  bool led = false;

  bool has(Source source) const { return source == Source::Card ? card : (source == Source::Internal ? internal : drive); }
};

// Photos turned the other way from the frame.
enum class OtherWay : uint8_t { Pairs, Crop, Whole };

struct Settings {
  static constexpr size_t kMostFolder = sizeof(FolderName), kMostTimeZone = 64;

  // Where the photos come from, and in which order
  Source source = Source::Card;
  char folder[kMostFolder] = ""; // only the photos in this folder; empty = all
  PhotoOrder order = PhotoOrder::Random;
  OtherWay other_way = OtherWay::Pairs;

  // When they change. NEXT always works
  FlowConfig timing;

  // How the frame hangs
  bool portrait = true, upside_down = false;
  bool led = true;
  char time_zone[kMostTimeZone] = ""; // as in the TZ variable of Unix; the phone writes it. Empty = UTC

  // Starting point for every photo. Only the tones, the dithering and the palette are used: see render_options()
  RenderOptions image;

  // Drawn over the photo
  bool icons = true, date = false, name = false;
  Bar bar = Bar::None;
  BarSize bar_size = BarSize::Normal;
  bool bar_at_bottom = false;
  LabelPlace place = LabelPlace::BottomLeft; // of date and name

  // For the bar with the day
  City city;
  bool fahrenheit = false;
};

const char *to_string(Source source);

Settings default_settings(const Panel &panel, const Features &features);

struct SettingsResult {
  bool readable = true;   // false = it is not JSON, and nothing has changed
  int refused = 0;        // values that do not make sense, or that this frame cannot use
  char first[40] = "";    // the first one, for example "photos.source"
  bool ok() const { return readable && refused == 0; }
};

// Changes only the values written in the JSON, so it is used both for the whole file and for a single change. Values that
// are refused stay as they were. Unknown names are ignored: they may come from a newer version.
SettingsResult read_settings(const char *json, size_t length, const Panel &panel, const Features &features, Settings &settings);
// false if memory runs out. The text ends with a zero, included in json.size().
bool write_settings(const Settings &settings, Buffer<char> &json);

enum class SettingsFile : uint8_t { Ok, Missing, Damaged };
// Starts from the defaults, which remain if the file is missing or damaged.
SettingsFile load_settings(const char *path, const Panel &panel, const Features &features, Settings &settings);
// If the power goes out halfway, the previous file remains.
bool save_settings(const char *path, const Settings &settings);

RenderOptions render_options(const Settings &settings, const Panel &panel);
// A number that changes with the settings that change how a photo is converted. Never 0.
uint32_t look_of(const Settings &settings, const Panel &panel);
// When the photos change, and whether the display has to follow the days. The photos sent from the phone stay.
FlowConfig timing_of(const Settings &settings);
// Only the parts that people want to see over the photo.
PhotoLabels shown_labels(const Settings &settings, PhotoLabels labels);
// The photos chosen, among those in folder, which is where settings.source keeps them. settings must stay where it is as long
// as the library is used. on_card: with the source Internal, folder is that of the SD card, and the photos of the phone are in
// one of their own.
Library::Config library_config(const Settings &settings, const Panel &panel, const char *folder, Library::Convert convert,
                               const PhotoLimits &limits = {}, bool on_card = false);

} // namespace pf
