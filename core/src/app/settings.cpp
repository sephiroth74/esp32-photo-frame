#include "photoframe/settings.h"
#include "app/json.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pf {

static constexpr size_t kMostJson = 16 * 1024;

// 2.2, not 2.2000000477. Also while reading: the same settings must be equal after a restart, or the photo is converted again.
static double rounded(float v) { return std::round(double(v) * 1000) / 1000; }

// In the order of each enum.
static constexpr const char *kSources[] = {"card", "internal", "drive"};
static constexpr const char *kOrders[] = {"random", "name"};
static constexpr const char *kOtherWays[] = {"pairs", "crop", "whole"};
static constexpr const char *kPlaces[kLabelPlaceCount] = {"bottom-left", "bottom-center", "bottom-right",
                                                          "top-left",    "top-center",    "top-right"};
static constexpr const char *kBars[] = {"none", "status", "day"};
static constexpr const char *kBarSizes[] = {"normal", "small"};
static constexpr const char *kBarPositions[] = {"top", "bottom"};
static constexpr const char *kOrientations[] = {"landscape", "portrait"};
static constexpr const char *kUnits[] = {"celsius", "fahrenheit"};
static constexpr const char *kColors[] = {"pure", "real"}; // of the inks: see Panel

const char *to_string(Source source) { return kSources[int(source)]; }

Settings default_settings(const Panel &panel, const Features &features) {
  Settings s;
  s.image = suggested_options(panel);
  for (int i = kSourceCount - 1; i >= 0; i--)
    if (features.has(Source(i)))
      s.source = Source(i);
  return s;
}

RenderOptions render_options(const Settings &settings, const Panel &panel) {
  RenderOptions options = settings.image;
  options.rotation = rotation_for(panel, settings.portrait, settings.upside_down);
  options.whole_if_turned = settings.other_way != OtherWay::Crop; // also for a photo left without a pair
  if (settings.bar == Bar::Day)
    options.room = room_beside_day_bar(panel, options.rotation, settings.bar_at_bottom);
  return options;
}

uint32_t look_of(const Settings &settings, const Panel &panel) {
  const RenderOptions o = render_options(settings, panel);
  const int32_t numbers[] = {kConversionVersion, o.rotation, int32_t(o.dither), o.palette != nullptr, int32_t(settings.other_way)};
  const float values[] = {o.strength, o.brightness, o.contrast, o.saturation};
  uint32_t crc = crc32(reinterpret_cast<const uint8_t *>(panel.id), std::strlen(panel.id));
  crc = crc32(reinterpret_cast<const uint8_t *>(numbers), sizeof(numbers), crc);
  crc = crc32(reinterpret_cast<const uint8_t *>(values), sizeof(values), crc);
  if (!o.room.empty()) // only then, so that the photos converted before there was one stay good
    crc = crc32(reinterpret_cast<const uint8_t *>(&o.room), sizeof(o.room), crc);
  return crc ? crc : 1;
}

PhotoLabels shown_labels(const Settings &settings, PhotoLabels labels) {
  for (PhotoLabel *label : {&labels.first, &labels.second}) {
    if (!settings.date || label->drawn & kDateDrawn)
      label->taken = {};
    if (!settings.name || label->drawn & kNameDrawn)
      label->name[0] = 0;
    label->drawn = 0;
  }
  return labels;
}

FlowConfig timing_of(const Settings &settings) {
  FlowConfig timing = settings.timing;
  timing.by_itself = timing.by_itself && settings.source != Source::Internal;
  timing.daily = settings.bar == Bar::Day;
  return timing;
}

Library::Config library_config(const Settings &settings, const Panel &panel, const char *folder, Library::Convert convert,
                               const PhotoLimits &limits, bool on_card) {
  Library::Config config;
  config.folder = folder;
  config.inside = settings.folder;
  config.panel = &panel;
  config.options = render_options(settings, panel);
  config.order = settings.order;
  config.pairs = settings.other_way == OtherWay::Pairs;
  config.convert = convert;
  config.limits = limits;
  if (settings.source == Source::Internal && on_card) {
    config.inside = config.new_photos; // only those that the phone has sent, not the others on the card
  } else if (settings.source == Source::Internal) {
    config.inside = config.new_photos = ""; // only what the phone sends, without folders
    config.keep_copies = false;             // there is already one of the photo on the display
    config.longest_name = 50;               // this file system accepts 64, with the number and the extension
  } else if (settings.source == Source::Drive) {
    config.inside = ""; // the folder is chosen in the Drive, and everything downloaded is from there
  }
  return config;
}

// ---- Reading ----

// Reads the values of a section, when they are there.
struct Section {
  JsonVariantConst json;
  const char *title;
  SettingsResult &result;

  void refuse(const char *name) const {
    if (result.refused++ == 0)
      std::snprintf(result.first, sizeof(result.first), "%s.%s", title, name);
  }

  // use() returns false if it does not like the value.
  template <typename T, typename Use> void value(const char *name, Use use) const {
    const JsonVariantConst found = json[name];
    if (!found.isUnbound() && !(found.is<T>() && use(found.as<T>())))
      refuse(name);
  }
  void flag(const char *name, bool &to) const {
    value<bool>(name, [&](bool v) { return to = v, true; });
  }
  void number(const char *name, float &to, float least, float most) const {
    value<float>(name, [&](float v) { return v >= least && v <= most ? (to = float(rounded(v)), true) : false; });
  }
  template <size_t N, typename Use> void choice(const char *name, const char *const (&names)[N], Use use) const {
    value<const char *>(name, [&](const char *v) {
      for (size_t i = 0; i < N; i++)
        if (std::strcmp(v, names[i]) == 0)
          return use(int(i));
      return false;
    });
  }
  // "23:00"
  void time(const char *name, uint16_t &to) const {
    value<const char *>(name, [&](const char *v) {
      const auto digit = [&](int i) { return v[i] >= '0' && v[i] <= '9'; };
      if (std::strlen(v) != 5 || !digit(0) || !digit(1) || v[2] != ':' || !digit(3) || !digit(4))
        return false;
      const int hour = (v[0] - '0') * 10 + v[1] - '0', minute = (v[3] - '0') * 10 + v[4] - '0';
      if (hour > 23 || minute > 59)
        return false;
      to = uint16_t(hour * 60 + minute);
      return true;
    });
  }
};

// Inside the card, without hidden folders: "holidays/sea".
static bool valid_folder(const char *path) {
  if (*path == '/')
    return false;
  for (const char *p = path; *p; p++)
    if (uint8_t(*p) < 32 || *p == '\\' || ((p == path || p[-1] == '/') && (*p == '.' || *p == '/')))
      return false;
  return true;
}

// Europe/Rome is "CET-1CEST,M3.5.0,M10.5.0/3". It is not checked here, only kept harmless: a strange one is taken as UTC.
static bool valid_time_zone(const char *zone) {
  for (const char *p = zone; *p; p++)
    if (!(*p >= '0' && *p <= '9') && !(*p >= 'A' && *p <= 'Z') && !(*p >= 'a' && *p <= 'z') && !std::strchr("<>+-,./:", *p))
      return false;
  return true;
}

SettingsResult read_settings(const char *text, size_t length, const Panel &panel, const Features &features, Settings &settings) {
  SettingsResult result;
  JsonDocument document;
  if (length > kMostJson || deserializeJson(document, text, length) || !document.is<JsonObjectConst>()) {
    result.readable = false;
    return result;
  }
  const auto section = [&](const char *title) { return Section{document[title], title, result}; };

  const Section photos = section("photos");
  photos.choice("source", kSources, [&](int i) { return features.has(Source(i)) ? (settings.source = Source(i), true) : false; });
  photos.value<JsonString>("folder", [&](JsonString v) {
    size_t size = v.size();
    size -= size > 0 && v.c_str()[size - 1] == '/';
    if (size >= sizeof(settings.folder) || std::strlen(v.c_str()) != v.size() || !valid_folder(v.c_str()))
      return false;
    std::memcpy(settings.folder, v.c_str(), size);
    settings.folder[size] = 0;
    return true;
  });
  photos.choice("order", kOrders, [&](int i) { return settings.order = PhotoOrder(i), true; });
  photos.choice("turned_other_way", kOtherWays, [&](int i) { return settings.other_way = OtherWay(i), true; });

  const Section change = section("change");
  change.flag("by_itself", settings.timing.by_itself);
  change.value<int>("every_minutes", [&](int v) { // the panels want some minutes between two refreshes
    return v >= 5 && v <= 30 * 24 * 60 ? (settings.timing.interval_s = uint32_t(v) * 60, true) : false;
  });
  change.flag("night_pause", settings.timing.night);
  change.time("night_from", settings.timing.night_start);
  change.time("night_to", settings.timing.night_end);

  const Section frame = section("frame");
  frame.choice("orientation", kOrientations, [&](int i) { return settings.portrait = i == 1, true; });
  frame.flag("upside_down", settings.upside_down);
  frame.flag("led", settings.led);
  frame.value<JsonString>("time_zone", [&](JsonString v) {
    if (v.size() >= sizeof(settings.time_zone) || std::strlen(v.c_str()) != v.size() || !valid_time_zone(v.c_str()))
      return false;
    std::memcpy(settings.time_zone, v.c_str(), v.size() + 1);
    return true;
  });

  const Section image = section("image");
  image.number("brightness", settings.image.brightness, 0.2f, 5);
  image.number("contrast", settings.image.contrast, 0.2f, 5);
  image.number("saturation", settings.image.saturation, 0, 3);
  image.value<const char *>("dithering", [&](const char *v) { return parse_dither(v, settings.image.dither); });
  image.number("dithering_strength", settings.image.strength, 0, 1);
  image.choice("colors", kColors, [&](int i) {
    if (i && !panel.measured)
      return false;
    settings.image.palette = i ? panel.measured : nullptr;
    return true;
  });

  const Section on_photo = section("on_photo");
  on_photo.flag("problem_icons", settings.icons);
  on_photo.value<bool>("status_bar", [&](bool v) { return settings.bar = v ? Bar::Status : Bar::None, true; }); // as it was before 2027
  for (const char *name : {"status_bar_size", "bar_size"})
    on_photo.choice(name, kBarSizes, [&](int i) { return settings.bar_size = BarSize(i), true; });
  for (const char *name : {"status_bar_position", "bar_position"})
    on_photo.choice(name, kBarPositions, [&](int i) { return settings.bar_at_bottom = i, true; });
  on_photo.choice("bar", kBars, [&](int i) { return settings.bar = Bar(i), true; });
  on_photo.flag("date", settings.date);
  on_photo.flag("name", settings.name);
  on_photo.choice("text_position", kPlaces, [&](int i) { return settings.place = LabelPlace(i), true; });

  const Section weather = section("weather");
  weather.value<JsonString>("city", [&](JsonString v) {
    if (v.size() >= City::kMostName || std::any_of(v.c_str(), v.c_str() + v.size(), [](char c) { return uint8_t(c) < 32; }))
      return false;
    std::memcpy(settings.city.name, v.c_str(), v.size() + 1);
    return true;
  });
  const auto position = [&](const char *name, float &to, float most) {
    weather.value<float>(name, [&](float v) { return v >= -most && v <= most ? (to = float(std::round(double(v) * 100) / 100), true) : false; });
  };
  position("latitude", settings.city.latitude, 90);
  position("longitude", settings.city.longitude, 180);
  weather.choice("unit", kUnits, [&](int i) { return settings.fahrenheit = i, true; });
  return result;
}

// ---- Writing ----

bool write_settings(const Settings &s, Buffer<char> &json) {
  JsonDocument document;
  document["version"] = 1;

  const JsonObject photos = document["photos"].to<JsonObject>();
  photos["source"] = kSources[int(s.source)];
  photos["folder"] = s.folder;
  photos["order"] = kOrders[int(s.order)];
  photos["turned_other_way"] = kOtherWays[int(s.other_way)];

  const JsonObject change = document["change"].to<JsonObject>();
  change["by_itself"] = s.timing.by_itself;
  change["every_minutes"] = s.timing.interval_s / 60;
  change["night_pause"] = s.timing.night;
  for (const bool from : {true, false}) {
    const unsigned minutes = (from ? s.timing.night_start : s.timing.night_end) % (24 * 60);
    char text[8];
    std::snprintf(text, sizeof(text), "%02u:%02u", minutes / 60, minutes % 60);
    change[from ? "night_from" : "night_to"] = text;
  }

  const JsonObject frame = document["frame"].to<JsonObject>();
  frame["orientation"] = kOrientations[s.portrait];
  frame["upside_down"] = s.upside_down;
  frame["led"] = s.led;
  frame["time_zone"] = s.time_zone;

  const JsonObject image = document["image"].to<JsonObject>();
  image["brightness"] = rounded(s.image.brightness);
  image["contrast"] = rounded(s.image.contrast);
  image["saturation"] = rounded(s.image.saturation);
  image["dithering"] = to_string(s.image.dither);
  image["dithering_strength"] = rounded(s.image.strength);
  image["colors"] = kColors[s.image.palette != nullptr];

  const JsonObject on_photo = document["on_photo"].to<JsonObject>();
  on_photo["problem_icons"] = s.icons;
  on_photo["bar"] = kBars[int(s.bar)];
  on_photo["bar_size"] = kBarSizes[int(s.bar_size)];
  on_photo["bar_position"] = kBarPositions[s.bar_at_bottom];
  on_photo["date"] = s.date;
  on_photo["name"] = s.name;
  on_photo["text_position"] = kPlaces[int(s.place)];

  const JsonObject weather = document["weather"].to<JsonObject>();
  weather["city"] = s.city.name;
  weather["latitude"] = rounded(s.city.latitude);
  weather["longitude"] = rounded(s.city.longitude);
  weather["unit"] = kUnits[s.fahrenheit];

  const size_t length = measureJsonPretty(document);
  return !document.overflowed() && json.resize(length + 1) && serializeJsonPretty(document, json.data(), json.size()) == length;
}

// ---- File ----

SettingsFile load_settings(const char *path, const Panel &panel, const Features &features, Settings &settings) {
  settings = default_settings(panel, features);
  FileReader file;
  if (file.open(path) != Status::Ok)
    return SettingsFile::Missing;
  Buffer<char> text;
  if (file.size() == 0 || file.size() > kMostJson || !text.resize(file.size()) ||
      file.read(reinterpret_cast<uint8_t *>(text.data()), text.size()) != text.size())
    return SettingsFile::Damaged;
  return read_settings(text.data(), text.size(), panel, features, settings).readable ? SettingsFile::Ok : SettingsFile::Damaged;
}

bool save_settings(const char *path, const Settings &settings) {
  Buffer<char> text;
  char temporary[300];
  if (size_t(std::snprintf(temporary, sizeof(temporary), "%s.tmp", path)) >= sizeof(temporary) || !write_settings(settings, text))
    return false;
  const FilePart part = {reinterpret_cast<const uint8_t *>(text.data()), text.size() - 1};
  return write_file(temporary, path, &part, 1);
}

} // namespace pf
