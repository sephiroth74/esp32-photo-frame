#include "photoframe/settings.h"
#include "test_util.h"
#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

using namespace pf;

static const Panel &kColor = *find_panel("GDEP073E01"), &kMono = *find_panel("GDEY075T7");
static constexpr Features kAll = {true, true, true, true}, kCardOnly = {true, false, false, false};

static std::string json_of(const Settings &settings) {
  Buffer<char> json;
  CHECK(write_settings(settings, json));
  CHECK(json.size() > 0 && std::strlen(json.data()) == json.size() - 1);
  return json.data() ? json.data() : "";
}

static SettingsResult read(const std::string &json, Settings &settings, const Features &features = kAll, const Panel &panel = kColor) {
  return read_settings(json.data(), json.size(), panel, features, settings);
}

static void test_defaults() {
  const Settings s = default_settings(kColor, kAll);
  CHECK(s.source == Source::Card && s.order == PhotoOrder::Random && !*s.folder);
  CHECK(s.timing.by_itself && s.timing.interval_s == 4 * 3600 && s.timing.night_start == 23 * 60 && s.timing.night_end == 7 * 60);
  CHECK(s.image.brightness == suggested_options(kColor).brightness && s.led && s.icons && s.bar == Bar::None && !s.city.chosen() && !s.fahrenheit);
  // The first source that the frame really has.
  CHECK(default_settings(kColor, {false, true, true, true}).source == Source::Internal);
  CHECK(default_settings(kColor, {false, false, true, true}).source == Source::Drive);
  const RenderOptions options = render_options(s, kColor);
  CHECK(options.rotation == rotation_for(kColor, true) && options.contrast == s.image.contrast);
  Settings turned = s;
  CHECK(s.other_way == OtherWay::Pairs && options.whole_if_turned);
  turned.other_way = OtherWay::Whole;
  CHECK(render_options(turned, kColor).whole_if_turned);
  turned.other_way = OtherWay::Crop;
  CHECK(!render_options(turned, kColor).whole_if_turned);
  const PhotoLabels labels = {label_for("sea.jpg", {2025, 8, 14, 0}), {}};
  CHECK(shown_labels(s, labels) == PhotoLabels{});
  turned.date = true;
  CHECK((shown_labels(turned, labels).first.taken == Date{2025, 8, 14, 0}) && !shown_labels(turned, labels).first.name[0]);
  turned.name = true;
  CHECK(shown_labels(turned, labels) == labels);
  PhotoLabels written = labels; // already on the photo: not a second time
  written.first.drawn = kDateDrawn;
  CHECK(shown_labels(turned, written).first.taken.year == 0 && shown_labels(turned, written).first.name[0]);
  written.first.drawn = kDateDrawn | kNameDrawn;
  CHECK(shown_labels(turned, written) == PhotoLabels{});
  CHECK(library_config(s, kColor, "/sd", nullptr).pairs && !library_config(turned, kColor, "/sd", nullptr).pairs);
  // The internal memory has no folders, and no room for copies.
  Settings own = s;
  std::strcpy(own.folder, "2025");
  CHECK(!std::strcmp(library_config(own, kColor, "/sd", nullptr).inside, "2025") && library_config(own, kColor, "/sd", nullptr).keep_copies);
  CHECK(timing_of(own) == own.timing);
  own.source = Source::Internal;
  CHECK(own.timing.by_itself && !timing_of(own).by_itself); // the photo stays until another one is sent
  const Library::Config inside = library_config(own, kColor, "/internal/photos", nullptr);
  CHECK(!*inside.inside && !*inside.new_photos && !inside.keep_copies && inside.longest_name + std::strlen(" 999.pfr1") <= 64);
  const Library::Config sent = library_config(own, kColor, "/sd", nullptr, {}, true); // with a card they all stay, in one folder
  CHECK(!std::strcmp(sent.inside, "Photo Frame") && !std::strcmp(sent.new_photos, sent.inside) && sent.keep_copies);
  CHECK(sent.longest_name == Library::Config().longest_name);
  own.source = Source::Drive; // that folder is on the card
  CHECK(!*library_config(own, kColor, "/sd", nullptr).inside && library_config(own, kColor, "/sd", nullptr).keep_copies && timing_of(own) == own.timing);

  const std::string expected = R"({
  "version": 1,
  "photos": {
    "source": "card",
    "folder": "",
    "order": "random",
    "turned_other_way": "pairs"
  },
  "change": {
    "by_itself": true,
    "every_minutes": 240,
    "night_pause": true,
    "night_from": "23:00",
    "night_to": "07:00"
  },
  "frame": {
    "orientation": "portrait",
    "upside_down": false,
    "led": true,
    "time_zone": ""
  },
  "image": {
    "brightness": 2.2,
    "contrast": 1.6,
    "saturation": 1.2,
    "dithering": "floyd-steinberg",
    "dithering_strength": 1,
    "colors": "pure"
  },
  "on_photo": {
    "problem_icons": true,
    "bar": "none",
    "bar_size": "normal",
    "bar_position": "top",
    "date": false,
    "name": false,
    "text_position": "bottom-left"
  },
  "weather": {
    "city": "",
    "latitude": 0,
    "longitude": 0,
    "unit": "celsius"
  }
})";
  std::string json = json_of(s);
  json.erase(std::remove(json.begin(), json.end(), '\r'), json.end());
  CHECK_MSG(json == expected, "%s", json.c_str());
}

static void test_round_trip() {
  Settings s = default_settings(kColor, kAll);
  const std::string changed = R"({"photos":{"source":"drive","folder":"Città/mare \"2026\"","order":"name","turned_other_way":"whole"},
    "change":{"by_itself":false,"every_minutes":5,"night_pause":false,"night_from":"00:00","night_to":"23:59"},
    "frame":{"orientation":"landscape","upside_down":true,"led":false},
    "image":{"brightness":0.75,"contrast":1,"saturation":0,"dithering":"jarvis","dithering_strength":0.5,"colors":"real"},
    "on_photo":{"problem_icons":false,"bar":"day","bar_size":"small","bar_position":"bottom","date":true,"name":true,"text_position":"top-center"},
    "weather":{"city":"Forlì","latitude":44.22268,"longitude":-12.0407,"unit":"fahrenheit"}})";
  CHECK(read(changed, s).ok());
  for (int i = 0; i < 2; i++) { // as read, and after writing and reading it again
    CHECK(s.source == Source::Drive && std::string(s.folder) == "Città/mare \"2026\"" && s.order == PhotoOrder::Name);
    CHECK(s.other_way == OtherWay::Whole && !s.timing.by_itself && s.timing.interval_s == 300 && !s.timing.night);
    CHECK(s.timing.night_start == 0 && s.timing.night_end == 23 * 60 + 59 && !s.portrait && s.upside_down && !s.led);
    CHECK(s.image.brightness == 0.75f && s.image.contrast == 1 && s.image.saturation == 0 && s.image.strength == 0.5f);
    CHECK(s.image.dither == Dither::Jarvis && s.image.palette == kColor.measured && !s.icons && s.bar == Bar::Day && s.date && s.name &&
          s.place == LabelPlace::TopCenter && s.bar_size == BarSize::Small && s.bar_at_bottom);
    CHECK(!std::strcmp(s.city.name, "Forlì") && s.city.latitude == 44.22f && s.city.longitude == -12.04f && s.fahrenheit && timing_of(s).daily);
    const std::string json = json_of(s);
    s = default_settings(kColor, kAll);
    CHECK(read(json, s).ok());
    CHECK(json_of(s) == json);
  }
}

static void test_partial() {
  Settings s = default_settings(kColor, kAll);
  s.timing.interval_s = 3600;
  CHECK(read(R"({"frame":{"led":false}})", s).ok() && !s.led && s.timing.interval_s == 3600);
  CHECK(read(R"({"frame":{"time_zone":"CET-1CEST,M3.5.0,M10.5.0/3"}})", s).ok() && !std::strcmp(s.time_zone, "CET-1CEST,M3.5.0,M10.5.0/3"));
  CHECK(read(R"({"frame":{"time_zone":"<+0330>-3:30"}})", s).ok());
  for (const std::string &bad : {std::string("Europe Rome"), std::string("a;b"), std::string(64, 'A')})
    CHECK(read("{\"frame\":{\"time_zone\":\"" + bad + "\"}}", s).refused == 1 && !std::strcmp(s.time_zone, "<+0330>-3:30"));
  CHECK(read("{}", s).ok());
  // As it was written before there were two bars.
  CHECK(read(R"({"on_photo":{"status_bar":true,"status_bar_size":"small","status_bar_position":"bottom"}})", s).ok());
  CHECK(s.bar == Bar::Status && s.bar_size == BarSize::Small && s.bar_at_bottom && !timing_of(s).daily);
  CHECK(read(R"({"on_photo":{"status_bar":false}})", s).ok() && s.bar == Bar::None);
  for (const std::string &bad : {std::string(R"("city":"a\nb")"), "\"city\":\"" + std::string(64, 'x') + '"', std::string("\"latitude\":91"),
                                 std::string("\"longitude\":-181"), std::string("\"unit\":\"kelvin\"")})
    CHECK_MSG(read("{\"weather\":{" + bad + "}}", s).refused == 1 && !s.city.chosen(), "%s", bad.c_str());
  CHECK(read(R"({"version":9,"new section":{"a":1},"photos":{"new value":[1,2]}})", s).ok());
  CHECK(read(R"({"photos":{"folder":"holidays/"}})", s).ok() && std::string(s.folder) == "holidays");
  CHECK(read(R"({"photos":{"folder":""}})", s).ok() && !*s.folder);
}

static void test_refused() {
  const Settings original = default_settings(kColor, kAll);
  const std::string before = json_of(original);
  for (const char *json : {
           R"({"photos":{"source":"usb"}})", R"({"photos":{"source":1}})", R"({"photos":{"source":null}})",
           R"({"photos":{"folder":"/etc"}})", R"({"photos":{"folder":"../x"}})", R"({"photos":{"folder":"a/../b"}})",
           R"({"photos":{"folder":".photoframe"}})", R"({"photos":{"folder":"a//b"}})", R"({"photos":{"folder":"a\u0000b"}})",
           R"({"photos":{"folder":"a\\b"}})", R"({"photos":{"folder":"a\nb"}})", R"({"photos":{"order":""}})",
           R"({"change":{"every_minutes":4}})", R"({"change":{"every_minutes":-240}})", R"({"change":{"every_minutes":43201}})",
           R"({"change":{"every_minutes":"60"}})", R"({"change":{"every_minutes":1e30}})", R"({"change":{"every_minutes":99999999999}})",
           R"({"change":{"by_itself":1}})", R"({"change":{"night_from":"24:00"}})", R"({"change":{"night_from":"7:00"}})",
           R"({"change":{"night_to":"07:60"}})", R"({"change":{"night_to":"07:000"}})", R"({"change":{"night_to":700}})",
           R"({"image":{"brightness":0}})", R"({"image":{"brightness":"2"}})", R"({"image":{"contrast":1e9}})",
           R"({"image":{"saturation":-1}})", R"({"image":{"dithering":"none"}})", R"({"image":{"dithering_strength":1.1}})",
           R"({"frame":{"orientation":"square"}})", R"({"on_photo":{"date":"yes"}})", R"({"on_photo":{"text_position":"middle"}})",
       }) {
    Settings s = original;
    const SettingsResult result = read(json, s);
    CHECK_MSG(result.readable && result.refused == 1 && !result.ok() && std::strchr(result.first, '.'), "%s", json);
    CHECK_MSG(json_of(s) == before, "%s", json);
  }
  // The good values next to a bad one are used.
  Settings s = original;
  const SettingsResult result = read(R"({"change":{"every_minutes":1,"night_pause":false},"frame":{"led":3}})", s);
  CHECK(result.refused == 2 && std::string(result.first) == "change.every_minutes" && !s.timing.night);
  CHECK(read("{\"photos\":{\"folder\":\"" + std::string(127, 'x') + "\"}}", s).ok() && std::strlen(s.folder) == 127);
  CHECK(read("{\"photos\":{\"folder\":\"" + std::string(128, 'x') + "\"}}", s).refused == 1);

  // What this frame does not have.
  s = default_settings(kMono, kCardOnly);
  CHECK(read(R"({"photos":{"source":"drive"}})", s, kCardOnly, kMono).refused == 1 && s.source == Source::Card);
  CHECK(read(R"({"image":{"colors":"real"}})", s, kCardOnly, kMono).refused == 1);
}

// The picture on the display is good as long as this number does not change.
static void test_look() {
  const Settings before = default_settings(*find_panel("GDEP073E01"), {true, false, false, true});
  const Panel &panel = *find_panel("GDEP073E01");
  const uint32_t look = look_of(before, panel);
  const auto changes = [&](auto change) {
    Settings after = before;
    change(after);
    return look_of(after, panel) != look;
  };
  CHECK(look != 0 && !changes([](Settings &) {}));
  CHECK(changes([](Settings &s) { s.portrait = false; }) && changes([](Settings &s) { s.upside_down = true; }));
  CHECK(changes([](Settings &s) { s.image.brightness = 1; }) && changes([](Settings &s) { s.image.contrast = 1; }));
  CHECK(changes([](Settings &s) { s.image.saturation = 1; }) && changes([](Settings &s) { s.image.strength = .5f; }));
  CHECK(changes([](Settings &s) { s.image.dither = Dither::Atkinson; }) && changes([&](Settings &s) { s.image.palette = panel.measured; }));
  CHECK(changes([](Settings &s) { s.other_way = OtherWay::Crop; }) && changes([](Settings &s) { s.other_way = OtherWay::Whole; }));
  CHECK(!changes([](Settings &s) { s.date = true, s.bar = Bar::Status, s.led = false, s.timing.interval_s = 900, s.order = PhotoOrder::Name; }));
  // The bar with the day takes its room from the photo, at the top or at the bottom.
  CHECK(changes([](Settings &s) { s.bar = Bar::Day; }) && !changes([](Settings &s) { s.bar = Bar::Status, s.bar_at_bottom = true; }));
  Settings day = before, low = before;
  day.bar = low.bar = Bar::Day, low.bar_at_bottom = true;
  CHECK(look_of(day, panel) != look_of(low, panel));
  CHECK((render_options(day, panel).room == Rect{0, 81, 480, 719}) && (render_options(low, panel).room == Rect{0, 0, 480, 719}));
  CHECK(render_options(before, panel).room.empty());
  CHECK(look_of(before, *find_panel("GDEB0709E01")) != look);
  Settings chosen = before, restarted = before; // what the page sends has more digits than the file
  CHECK(read(R"({"image":{"brightness":2.78721437,"dithering_strength":0.33333}})", chosen).ok() && read(json_of(chosen), restarted).ok());
  CHECK(look_of(chosen, panel) == look_of(restarted, panel) && look_of(chosen, panel) != look);
}

static void test_not_json() {
  Settings s = default_settings(kColor, kAll);
  const std::string before = json_of(s);
  std::string deep;
  for (int i = 0; i < 5000; i++)
    deep += "[";
  for (const std::string &text : {std::string(), std::string("hello"), std::string("[1,2]"), std::string("3"), std::string("null"),
                                  std::string("{\"frame\":{\"led\":false}"), std::string(100, '\0'), deep, "{\"a\":" + deep,
                                  "{\"frame\":{\"led\":false}, \"a\":\"" + std::string(17000, 'x') + "\"}"}) {
    CHECK_MSG(!read(text, s).readable, "%.30s", text.c_str());
    CHECK(json_of(s) == before);
  }
  // Whatever arrives: no crash, and settings that can still be written and read.
  const std::string good = before;
  uint32_t seed = 7;
  const auto next = [&seed](size_t limit) {
    seed = seed * 1664525u + 1013904223u;
    return size_t((uint64_t(seed) * limit) >> 32);
  };
  for (int i = 0; i < 5000; i++) {
    std::string text = good;
    for (size_t k = 0, count = 1 + next(3); k < count; k++)
      text[next(text.size())] = char(next(256));
    read(text, s);
    Settings copy = default_settings(kColor, kAll);
    CHECK(read(json_of(s), copy).ok() && json_of(copy) == json_of(s));
  }
}

static void test_file() {
  char folder[] = "/tmp/photoframe-test-XXXXXX";
  CHECK(mkdtemp(folder) != nullptr);
  const std::string path = std::string(folder) + "/settings.json";
  Settings s;
  CHECK(load_settings(path.c_str(), kColor, kAll, s) == SettingsFile::Missing && json_of(s) == json_of(default_settings(kColor, kAll)));
  s.timing.interval_s = 7200;
  CHECK(save_settings(path.c_str(), s));
  s.timing.interval_s = 10800;
  CHECK(save_settings(path.c_str(), s)); // in place of the previous one
  Settings again;
  CHECK(load_settings(path.c_str(), kColor, kAll, again) == SettingsFile::Ok && again.timing.interval_s == 10800);

  // A write cut short by a power failure leaves the previous file.
  if (FILE *f = std::fopen((path + ".tmp").c_str(), "wb")) {
    std::fputs("{\"change\":{\"every", f);
    std::fclose(f);
  }
  CHECK(load_settings(path.c_str(), kColor, kAll, again) == SettingsFile::Ok && again.timing.interval_s == 10800);
  CHECK(save_settings(path.c_str(), s) && access((path + ".tmp").c_str(), F_OK) != 0);

  CHECK(truncate(path.c_str(), 100) == 0);
  CHECK(load_settings(path.c_str(), kColor, kAll, again) == SettingsFile::Damaged && again.timing.interval_s == 4 * 3600);
  CHECK(truncate(path.c_str(), 0) == 0);
  CHECK(load_settings(path.c_str(), kColor, kAll, again) == SettingsFile::Damaged);
  CHECK(!save_settings((std::string(folder) + "/missing/settings.json").c_str(), s));
  unlink(path.c_str());
  CHECK(rmdir(folder) == 0);
}

int main() {
  test_defaults();
  test_round_trip();
  test_partial();
  test_refused();
  test_look();
  test_not_json();
  test_file();
  return test_result();
}
