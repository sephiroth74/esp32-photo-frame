#include "photoframe/web_api.h"
#include "app/json.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pf {

static constexpr size_t kMostRequest = 1024;

int wifi_bars(int dbm) { return dbm >= -65 ? 3 : (dbm >= -77 ? 2 : 1); }

// The names used by the texts in i18n/.
static const char *problem_name(Problem problem) {
  static constexpr const char *names[] = {"",        "card_missing", "card_unreadable",   "photos_unreadable",
                                          "network", "drive_login",  "drive_unreachable", "internal"};
  return names[uint8_t(problem)];
}

static const char *screen_name(Screen screen) {
  static constexpr const char *names[] = {"", "welcome", "photo", "connect", "no_photos", "problem", "battery", "confirm_reset"};
  return names[uint8_t(screen)];
}

static constexpr const char *kFits[] = {"", "pairs", "crop", "whole"}; // as in the settings

static void write_label(const PhotoLabel &label, const char *path, JsonObject photo) {
  if (*path)
    photo["path"] = path;
  photo["name"] = static_cast<const char *>(label.name);
  if (label.taken.year) {
    char day[16];
    std::snprintf(day, sizeof(day), "%04d-%02d-%02d", label.taken.year % 10000, label.taken.month % 100, label.taken.day % 100);
    photo["taken"] = day;
  }
  if (label.drawn & kDateDrawn)
    photo["drawn"].add("date");
  if (label.drawn & kNameDrawn)
    photo["drawn"].add("name");
}

bool write_status(const WebStatus &s, const Settings &settings, Buffer<char> &json) {
  static constexpr const char *modes[] = {"setup", "code", "ready"};
  JsonDocument document;
  document["mode"] = modes[int(s.mode)];
  if (s.mode == WebStatus::Mode::Code)
    return write_json(document, json);

  document["display"] = screen_name(s.shown);
  document["refreshing"] = s.refreshing;
  document["address"] = s.names.address;
  document["hotspot"] = s.names.network;
  document["version"] = s.version;
  if (s.next_change >= 0) {
    char time[8];
    std::snprintf(time, sizeof(time), "%02d:%02d", s.next_change / 60 % 24, s.next_change % 60);
    document["next_change"] = time;
  }
  if (s.panel) {
    const JsonObject panel = document["panel"].to<JsonObject>();
    panel["id"] = s.panel->id;
    panel["width"] = s.panel->width;
    panel["height"] = s.panel->height;
    panel["ppi"] = s.panel->ppi;
    const double diagonal = std::sqrt(double(s.panel->width) * s.panel->width + double(s.panel->height) * s.panel->height);
    panel["inches"] = std::round(diagonal / s.panel->ppi * 10) / 10;
    panel["colors"] = s.panel->mode == ColorMode::SixColor ? 6 : 2;
  }
  const JsonObject features = document["features"].to<JsonObject>();
  features["card"] = s.features.card;
  features["internal"] = s.features.internal;
  features["drive"] = s.features.drive;
  features["led"] = s.features.led;

  if (s.has_battery) {
    const JsonObject battery = document["battery"].to<JsonObject>();
    if (s.battery >= 0)
      battery["percent"] = s.battery;
  }
  document["cable"] = s.usb;
  document["clock"] = s.clock;
  const JsonObject wifi = document["wifi"].to<JsonObject>();
  wifi["network"] = s.home;
  wifi["bars"] = s.bars;
  wifi["lost"] = s.home_lost;
  wifi["own"] = !*s.home;
  document["card"]["present"] = s.card;
  if (s.card && s.photos >= 0)
    document["card"]["photos"] = s.photos;
  if (s.picture) {
    char tag[12];
    std::snprintf(tag, sizeof(tag), "%08x", unsigned(s.picture));
    document["picture"] = tag;
    document["outdated"] = !s.panel || s.look != look_of(settings, *s.panel);
    document["prepared"] = s.prepared;
  }
  const JsonArray photo = document["photo"].to<JsonArray>();
  if (!s.labels.first.empty())
    write_label(s.labels.first, s.paths.first, photo.add<JsonObject>());
  if (!s.labels.second.empty())
    write_label(s.labels.second, s.paths.second, photo.add<JsonObject>());
  if (s.drive.state != DriveLink::State::None) {
    static constexpr const char *states[] = {"", "off", "on", "expired"};
    const JsonObject drive = document["drive"].to<JsonObject>();
    drive["state"] = states[int(s.drive.state)];
    if (s.drive.state != DriveLink::State::Off) {
      drive["account"] = s.drive.account;
      if (*s.drive.folder)
        drive["folder"] = s.drive.folder_name, drive["id"] = s.drive.folder;
      if (s.drive_checking)
        drive["checking"] = true;
      if (*s.drive.folder && s.drive_photos >= 0) {
        drive["photos"] = s.drive_photos;
        if (s.drive_ready >= 0)
          drive["ready"] = s.drive_ready;
        if (s.drive_checked)
          drive["checked"] = s.drive_checked * 1000;
      }
    }
  }
  if (s.weather.sky != Sky::Unknown) {
    const JsonObject weather = document["weather"].to<JsonObject>();
    weather["sky"] = to_string(s.weather.sky);
    weather["high"] = s.weather.high;
    weather["low"] = s.weather.low;
  }
  const JsonObject memory = document["memory"].to<JsonObject>();
  memory["used"] = uint64_t(s.memory_used) * 1024;
  memory["total"] = uint64_t(s.memory_total) * 1024;
  const JsonArray problems = document["problems"].to<JsonArray>();
  if (s.problem != Problem::None) {
    const JsonObject problem = problems.add<JsonObject>();
    problem["id"] = problem_name(s.problem);
    problem["code"] = problem_code(s.problem);
  }

  Buffer<char> choices;
  if (!write_settings(settings, choices))
    return false;
  document["settings"] = serialized(static_cast<const char *>(choices.data()), choices.size() - 1);
  return write_json(document, json);
}

bool write_details(const WebDetails &d, Buffer<char> &json) {
  JsonDocument document;
  document["board"] = d.board;
  document["id"] = d.id;
  const JsonObject chip = document["chip"].to<JsonObject>();
  char revision[12];
  std::snprintf(revision, sizeof(revision), "%d.%d", d.revision / 100, d.revision % 100);
  chip["model"] = d.chip, chip["revision"] = revision, chip["cores"] = d.cores, chip["mhz"] = d.mhz;
  if (d.celsius)
    chip["celsius"] = d.celsius;
  const auto memory = [&](const char *name, uint32_t total, uint32_t free) {
    if (!total)
      return JsonObject();
    const JsonObject one = document[name].to<JsonObject>();
    one["total"] = uint64_t(total) * 1024, one["free"] = uint64_t(free) * 1024;
    return one;
  };
  if (const JsonObject ram = memory("ram", d.ram, d.ram_free); ram)
    ram["least"] = uint64_t(d.ram_least) * 1024;
  memory("psram", d.psram, d.psram_free);
  document["flash"] = uint64_t(d.flash) * 1024;
  const JsonObject software = document["software"].to<JsonObject>();
  software["version"] = d.version, software["build"] = d.build, software["system"] = d.system, software["language"] = d.language;
  software["used"] = uint64_t(d.program) * 1024, software["room"] = uint64_t(d.program_room) * 1024;
  if (d.card) {
    const JsonObject card = document["card"].to<JsonObject>();
    card["type"] = d.card_type, card["format"] = d.card_format, card["bus"] = d.card_bus, card["khz"] = d.card_khz;
    card["total"] = d.card_size, card["free"] = d.card_free;
  }
  if (d.dbm) {
    const JsonObject wifi = document["wifi"].to<JsonObject>();
    wifi["dbm"] = d.dbm, wifi["channel"] = d.channel, wifi["address"] = d.address;
  }
  if (d.millivolts)
    document["millivolts"] = d.millivolts;
  document["running"] = d.running;
  document["started"] = d.started;
  document["woke"]["by_itself"] = d.by_itself, document["woke"]["by_button"] = d.by_button;
  document["faults"] = d.faults;
  return write_json(document, json);
}

// ---- Photos ----

void PhotoListWriter::put(const char *text, size_t length) {
  if (length_ + length > room_ && !full_) {
    const size_t room = std::max(room_ * 2, size_t(16 * 1024));
    char *more = static_cast<char *>(allocate(room));
    full_ = !more;
    if (full_)
      return;
    if (text_)
      std::memcpy(more, text_, length_);
    release(text_);
    text_ = more, room_ = room;
  }
  if (full_)
    return;
  std::memcpy(text_ + length_, text, length);
  length_ += length;
}

void PhotoListWriter::add(const ListedPhoto &photo) {
  const auto put = [this](const char *text) { this->put(text, std::strlen(text)); };
  const auto put_path = [&](const char *path) {
    for (const char *c = path; *c; c++) { // control characters cannot be there
      if (*c == '"' || *c == '\\')
        this->put("\\", 1);
      this->put(c, 1);
    }
  };
  put(length_ ? ",\n{\"path\":\"" : "[{\"path\":\"");
  put_path(photo.path);
  if (*photo.with)
    put("\",\"with\":\""), put_path(photo.with);
  char rest[80];
  const char *problem = photo.status == Status::Ok                                                    ? nullptr
                        : photo.status == Status::UnsupportedPhoto                                   ? "format"
                        : photo.status == Status::PhotoTooLarge                                      ? "large"
                        : photo.status == Status::WrongPanel                                         ? "panel"
                                                                                                     : "damaged";
  std::snprintf(rest, sizeof(rest), "\",\"bytes\":%llu,\"changed\":%lld%s%s%s}", static_cast<unsigned long long>(photo.bytes),
                static_cast<long long>(photo.changed), problem ? ",\"problem\":\"" : "", problem ? problem : "", problem ? "\"" : "");
  put(rest);
}

bool PhotoListWriter::finish() {
  put(length_ ? "]" : "[]", length_ ? 1 : 2);
  return !full_;
}

OwnResult read_own(const char *json, size_t length, PhotoOwn &own) {
  JsonDocument document;
  OwnResult result;
  if (deserializeJson(document, json, length) || !document.is<JsonObject>())
    return result;
  result.readable = result.ok = true;
  const auto number = [&](const char *name, float &value, float least, float most) {
    const JsonVariantConst given = document[name];
    if (given.isNull()) {
      if (!given.isUnbound())
        value = PhotoOwn::kSame;
    } else if (given.is<float>() && given.as<float>() >= least && given.as<float>() <= most) {
      value = given.as<float>();
    } else {
      result.ok = false;
    }
  };
  number("brightness", own.brightness, 0.2f, 5); // as in settings.cpp
  number("contrast", own.contrast, 0.2f, 5);
  number("saturation", own.saturation, 0, 3);
  number("dithering_strength", own.strength, 0, 1);
  if (const JsonVariantConst dithering = document["dithering"]; dithering.isNull()) {
    if (!dithering.isUnbound())
      own.dither = PhotoOwn::kSameDither;
  } else if (Dither method; dithering.is<const char *>() && parse_dither(dithering.as<const char *>(), method)) {
    own.dither = int(method);
  } else {
    result.ok = false;
  }
  if (const JsonVariantConst fit = document["fit"]; !fit.isUnbound()) {
    const char *name = fit.isNull() ? "" : (fit.is<const char *>() ? fit.as<const char *>() : "?");
    bool found = false;
    for (int i = 0; i < 4; i++)
      if (!std::strcmp(name, kFits[i]))
        own.fit = PhotoOwn::Fit(i), found = true;
    result.ok = result.ok && found;
  }
  return result;
}

bool write_own(const PhotoOwn &own, Buffer<char> &json) {
  JsonDocument document;
  document.to<JsonObject>();
  const auto number = [&](const char *name, float value) {
    if (value >= 0)
      document[name] = std::round(double(value) * 1000) / 1000;
  };
  number("brightness", own.brightness);
  number("contrast", own.contrast);
  number("saturation", own.saturation);
  if (own.dither >= 0)
    document["dithering"] = to_string(Dither(own.dither));
  number("dithering_strength", own.strength);
  if (own.fit != PhotoOwn::Fit::Same)
    document["fit"] = kFits[int(own.fit)];
  if (*own.with)
    document["with"] = own.with;
  if (own.second)
    document["second"] = true;
  return write_json(document, json);
}

bool read_paths(const char *json, size_t length, void *to, void (*use)(void *to, const char *path)) {
  JsonDocument document;
  if (deserializeJson(document, json, length) || !document["photos"].is<JsonArray>())
    return false;
  for (const JsonVariantConst path : document["photos"].as<JsonArrayConst>())
    if (path.is<const char *>())
      use(to, path.as<const char *>());
  return true;
}

// ---- WiFi ----

int tidy_networks(FoundNetwork *networks, int count) {
  std::stable_sort(networks, networks + count, [](const FoundNetwork &a, const FoundNetwork &b) { return a.dbm > b.dbm; });
  int kept = 0;
  for (int i = 0; i < count; i++) {
    const auto same = [&](const FoundNetwork &other) { return std::strcmp(other.name, networks[i].name) == 0; };
    if (*networks[i].name && std::none_of(networks, networks + kept, same))
      networks[kept++] = networks[i];
  }
  return kept;
}

bool write_networks(const FoundNetwork *networks, int count, Buffer<char> &json) {
  JsonDocument document;
  const JsonArray list = document.to<JsonArray>();
  for (int i = 0; i < count; i++) {
    const JsonObject network = list.add<JsonObject>();
    network["name"] = static_cast<const char *>(networks[i].name);
    network["bars"] = wifi_bars(networks[i].dbm);
    network["open"] = networks[i].open;
  }
  return write_json(document, json);
}

bool write_text(const char *name, const char *value, Buffer<char> &json) {
  JsonDocument document;
  document[name] = value;
  return write_json(document, json);
}

bool write_sizes(const Size *sizes, int count, Buffer<char> &json) {
  JsonDocument document;
  const JsonArray list = document.to<JsonArray>();
  for (int i = 0; i < count; i++) {
    if (sizes[i] == Size{}) {
      list.add(nullptr);
      continue;
    }
    const JsonArray size = list.add<JsonArray>();
    size.add(sizes[i].w);
    size.add(sizes[i].h);
  }
  return write_json(document, json);
}

bool write_folders(const FolderName *names, int count, Buffer<char> &json) {
  JsonDocument document;
  const JsonArray list = document.to<JsonArray>();
  for (int i = 0; i < count; i++)
    list.add(static_cast<const char *>(names[i].path));
  return write_json(document, json);
}

bool write_joining(Joining state, const char *network, Buffer<char> &json) {
  static constexpr const char *names[] = {"no", "trying", "joined", "wrong", "far", "failed"};
  JsonDocument document;
  document["state"] = names[int(state)];
  document["network"] = network;
  return write_json(document, json);
}

// ---- Requests ----

static bool parse(const char *json, size_t length, JsonDocument &document) {
  return length <= kMostRequest && !deserializeJson(document, json, length) && document.is<JsonObjectConst>();
}

static bool copy(JsonVariantConst from, char *to, size_t size) {
  if (!from.is<JsonString>())
    return false;
  const JsonString text = from.as<JsonString>();
  if (text.size() >= size || std::strlen(text.c_str()) != text.size())
    return false;
  std::memcpy(to, text.c_str(), text.size() + 1);
  return true;
}

bool read_join(const char *json, size_t length, JoinRequest &request) {
  JsonDocument document;
  JoinRequest read;
  if (!parse(json, length, document) || !copy(document["network"], read.network, sizeof(read.network)) || !*read.network)
    return false;
  if (!document["password"].isNull() && !copy(document["password"], read.password, sizeof(read.password)))
    return false;
  const size_t letters = std::strlen(read.password);
  if (letters && letters < 8)
    return false;
  request = read;
  return true;
}

bool read_flag(const char *json, size_t length, const char *name, bool &value) {
  JsonDocument document;
  if (!parse(json, length, document) || !document[name].is<bool>())
    return false;
  value = document[name].as<bool>();
  return true;
}

bool read_number(const char *json, size_t length, const char *name, int64_t &value) {
  JsonDocument document;
  if (!parse(json, length, document) || !document[name].is<int64_t>())
    return false;
  value = document[name].as<int64_t>();
  return true;
}

bool read_text(const char *json, size_t length, const char *name, char *value, size_t size) {
  JsonDocument document;
  return parse(json, length, document) && copy(document[name], value, size);
}

} // namespace pf
