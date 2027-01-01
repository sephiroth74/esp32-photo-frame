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

static void write_label(const PhotoLabel &label, JsonObject photo) {
  photo["name"] = static_cast<const char *>(label.name);
  if (label.taken.year) {
    char day[16];
    std::snprintf(day, sizeof(day), "%04d-%02d-%02d", label.taken.year % 10000, label.taken.month % 100, label.taken.day % 100);
    photo["taken"] = day;
  }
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
  for (const PhotoLabel *label : {&s.labels.first, &s.labels.second})
    if (!label->empty())
      write_label(*label, photo.add<JsonObject>());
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
