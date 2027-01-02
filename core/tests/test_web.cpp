// Who may use the web interface, and the messages it exchanges with the pages.
#include "photoframe/web_api.h"
#include "photoframe/local_name.h"
#include "test_util.h"
#include <set>

using namespace pf;

static const Panel &kPanel = *find_panel("GDEP073E01");
static constexpr Features kFeatures = {true, false, false, true};

static void test_names() {
  const uint8_t mac[6] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0x0b};
  const FrameNames names = names_for(mac);
  CHECK(!std::strcmp(names.network, "PhotoFrame-0B") && !std::strcmp(names.host, "photoframe-0b"));
  CHECK(!std::strcmp(names.address, "photoframe-0b.local"));

  std::set<char> used;
  for (int first = 0; first < 256; first++) {
    const uint8_t random[8] = {uint8_t(first), 1, 2, 3, 4, 5, 6, uint8_t(255 - first)};
    char password[kPasswordSize];
    make_password(random, password);
    CHECK(std::strlen(password) == 9 && password[4] == '-');
    used.insert(password[0]);
  }
  CHECK(used.size() == 31);
  for (const char unclear : std::string("0o1il"))
    CHECK(!used.count(unclear));

  const char ip[] = "192.168.1.87";
  for (const char *ours : {"photoframe-0b.local", "PhotoFrame-0B.local", "photoframe-0b", "192.168.1.87", "192.168.1.87:80"})
    CHECK_MSG(is_our_host(ours, names, ip), "%s", ours);
  for (const char *other : {"", ":80", "captive.apple.com", "photoframe-0c.local", "192.168.1.8", "192.168.1.870", "photoframe-0b.local.evil.com"})
    CHECK_MSG(!is_our_host(other, names, ip), "%s", other);
}

// A question as computers send it: kinds are those asked about the same name, written in full only the first time.
static std::vector<uint8_t> question(const char *host, std::vector<int> kinds) {
  std::vector<uint8_t> packet = {0x12, 0x34, 0, 0, 0, uint8_t(kinds.size()), 0, 0, 0, 0, 0, 0};
  for (size_t i = 0; i < kinds.size(); i++) {
    if (i) {
      packet.insert(packet.end(), {0xC0, 12});
    } else {
      packet.push_back(uint8_t(std::strlen(host)));
      packet.insert(packet.end(), host, host + std::strlen(host));
      const uint8_t local[] = {5, 'l', 'o', 'c', 'a', 'l', 0};
      packet.insert(packet.end(), local, local + sizeof(local));
    }
    packet.insert(packet.end(), {0, uint8_t(kinds[i]), 0x80, 1});
  }
  return packet;
}

static void test_local_name() {
  const char host[] = "photoframe-0b";
  uint8_t answer[kMostNoIpv6];
  const auto ask = [&](const std::vector<uint8_t> &q, bool to_all) { return say_no_ipv6(q.data(), q.size(), host, to_all, answer); };
  constexpr int kIpv4 = 1, kPointer = 12, kIpv6 = 28, kHttps = 65;

  const std::string name = std::string("\x0d") + host + "\x05local" + '\0';
  const std::string only_ipv4 = name + std::string("\0\x01\x40", 3);
  CHECK(ask(question("PhotoFrame-0B", {kIpv4, kIpv6}), true) == 12 + name.size() + 10 + only_ipv4.size()); // capitals do not count
  CHECK(!std::memcmp(answer, "\0\0\x84\0\0\0\0\1\0\0\0\0", 12) && !std::memcmp(answer + 12, name.data(), name.size()));
  CHECK(!std::memcmp(answer + 12 + name.size(), "\0\x2f\x80\1\0\0\0\x78\0", 9) && answer[12 + name.size() + 9] == only_ipv4.size());
  CHECK(!std::memcmp(answer + 12 + name.size() + 10, only_ipv4.data(), only_ipv4.size()));

  // Programs that ask by themselves want their question back.
  CHECK(ask(question(host, {kIpv6}), false) == 12 + name.size() + 4 + name.size() + 10 + only_ipv4.size());
  CHECK(!std::memcmp(answer, "\x12\x34\x84\0\0\1\0\1", 8) && !std::memcmp(answer + 12 + name.size(), "\0\x1c\0\1", 4));
  CHECK(!ask(question(host, {kIpv4, kIpv6}), false) && ask(question(host, {kHttps}), true));

  CHECK(!ask(question(host, {kIpv4}), true) && !ask(question(host, {kPointer}), true)); // others answer to these
  for (const char *other : {"photoframe-0c", "photoframe-0", "photoframe-0bb", "b"})
    CHECK_MSG(!ask(question(other, {kIpv6}), true), "%s", other);
  std::vector<uint8_t> packet = question(host, {kIpv6});
  packet[2] = 0x84; // the answer of someone else
  CHECK(!ask(packet, true));

  // Cut anywhere, or made to never end.
  const std::vector<uint8_t> whole = question(host, {kIpv4, kIpv6});
  for (size_t size = 0; size < whole.size(); size++)
    CHECK_MSG(!ask(std::vector<uint8_t>(whole.begin(), whole.begin() + long(size)), true), "%zu", size);
  for (const std::vector<uint8_t> &name : std::vector<std::vector<uint8_t>>{{0xC0, 12}, {1, 'a', 0xC0, 12}, {0xC0, 200}, {0xFF, 0xFF}, {64}, {63, 'a'}}) {
    packet = {0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0};
    packet.insert(packet.end(), name.begin(), name.end());
    CHECK(!ask(packet, true));
  }
}

static void test_code() {
  using Answer = Access::Answer;
  Access access;
  CHECK(access.enter("000000", 1) == Answer::Wrong && access.enter("", 1) == Answer::Wrong); // no code on the display
  access.new_code(4294967295u);
  CHECK(!std::strcmp(access.code(), "967295"));
  access.new_code(1000042);
  CHECK(!std::strcmp(access.code(), "000042"));
  CHECK(access.enter("000 042", 2) == Answer::Ok && access.attempts_left() == 5);

  for (const char *wrong : {"000043", "00004", "0000420", "abcdef"})
    CHECK(access.enter(wrong, 10) == Answer::Wrong);
  CHECK(access.attempts_left() == 1);
  access.new_code(7); // another code does not give other attempts
  CHECK(access.enter("000008", 10) == Answer::Blocked && access.blocked_for(10) == 60);
  CHECK(access.enter("000007", 69) == Answer::Blocked && access.blocked_for(69) == 1); // not even the right one
  CHECK(access.blocked_for(70) == 0 && access.enter("000001", 70) == Answer::Wrong && access.attempts_left() == 4);
  CHECK(access.enter("000007", 71) == Answer::Ok && access.attempts_left() == 5);

  // The clock starts again after 136 years: a block that crosses that moment still ends.
  for (int i = 0; i < 5; i++)
    access.enter("x", UINT32_MAX - 10);
  CHECK(access.blocked_for(UINT32_MAX) == 50 && access.blocked_for(20) == 29 && access.blocked_for(49) == 0);
  access.use_code("");
  CHECK(access.enter("000007", 60) == Answer::Wrong);
}

static void test_sessions() {
  Access access;
  CHECK(!access.allowed("") && !access.allowed("00000000000000000000000000000000"));
  uint8_t random[16] = {0xab, 0, 0xff};
  const std::string first = access.open_session(random);
  CHECK(first == "ab00ff00000000000000000000000000" && access.allowed(first.c_str()));
  CHECK(!access.allowed((first + "0").c_str()) && !access.allowed(first.substr(1).c_str()));
  Access restarted;
  restarted.restore(access.sessions());
  CHECK(restarted.allowed(first.c_str()));
  std::string last;
  for (int i = 1; i <= Access::kMostSessions; i++) {
    CHECK(restarted.allowed(first.c_str()));
    random[1] = uint8_t(i);
    last = restarted.open_session(random);
  }
  CHECK(!restarted.allowed(first.c_str()) && restarted.allowed(last.c_str())); // the oldest left
}

static std::string status_of(const WebStatus &status, const Settings &settings) {
  Buffer<char> json;
  CHECK(write_status(status, settings, json));
  return json.data() ? json.data() : "";
}
static bool has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

static void test_status() {
  Settings settings = default_settings(kPanel, kFeatures);
  WebStatus s;
  const uint8_t mac[6] = {0, 0, 0, 0, 0, 0xa7};
  s.names = names_for(mac);
  s.panel = &kPanel;
  s.features = kFeatures;
  s.version = "2.0.0";
  std::strcpy(s.home, "Rete \"di\" casa 🏠");

  s.mode = WebStatus::Mode::Code;
  CHECK(status_of(s, settings) == "{\"mode\":\"code\"}"); // nothing else for those who have not entered the code

  s.mode = WebStatus::Mode::Ready;
  s.shown = Screen::Connect;
  s.has_battery = true;
  s.battery = 78;
  s.next_change = 15 * 60 + 5;
  s.bars = 2;
  s.card = true;
  s.memory_used = 300, s.memory_total = 10112;
  std::string json = status_of(s, settings);
  for (const char *part : {"\"mode\":\"ready\"", "\"display\":\"connect\"", "\"address\":\"photoframe-a7.local\"", "\"next_change\":\"15:05\"",
                           "\"battery\":{\"percent\":78}", "\"cable\":false", "\"network\":\"Rete \\\"di\\\" casa 🏠\"", "\"bars\":2", "\"own\":false",
                           "\"card\":{\"present\":true}", "\"used\":307200", "\"problems\":[]", "\"inches\":7.3", "\"colors\":6", "\"source\": \"card\""})
    CHECK_MSG(has(json, part), "%s in %s", part, json.c_str());

  s.battery = -1;
  s.next_change = -1;
  s.home[0] = 0;
  s.problem = Problem::CardMissing;
  json = status_of(s, settings);
  CHECK(has(json, "\"battery\":{}") && !has(json, "next_change") && has(json, "\"own\":true"));
  CHECK(has(json, "{\"id\":\"card_missing\",\"code\":\"SD-01\"}"));
  s.has_battery = false;
  CHECK(!has(status_of(s, settings), "\"battery\""));

  CHECK(has(json, "\"photo\":[]") && !has(json, "picture") && !has(json, "\"photos\":1"));
  s.photos = 12;
  s.picture = 0xab12;
  s.look = look_of(settings, *s.panel) + 1;
  std::strcpy(s.labels.first.name, "Gita \"al lago\"");
  s.labels.first.taken = {2026, 5, 1, 5};
  s.labels.second.taken = {1999, 12, 31, 5};
  s.labels.second.drawn = kDateDrawn;
  std::strcpy(s.paths.first, "2026/lago.jpg");
  json = status_of(s, settings);
  CHECK(has(json, "\"card\":{\"present\":true,\"photos\":12}") && has(json, "\"picture\":\"0000ab12\",\"outdated\":true,\"prepared\":false"));
  CHECK_MSG(has(json, "\"photo\":[{\"path\":\"2026/lago.jpg\",\"name\":\"Gita \\\"al lago\\\"\",\"taken\":\"2026-05-01\"},"
                      "{\"name\":\"\",\"taken\":\"1999-12-31\",\"drawn\":[\"date\"]}]"), "%s",
            json.c_str());

  s.look--;
  CHECK(has(status_of(s, settings), "\"outdated\":false") && !has(json, "\"sky\""));
  s.weather = {Sky::PartlyCloudy, 11, -2};
  CHECK(has(status_of(s, settings), "\"weather\":{\"sky\":\"partly_cloudy\",\"high\":11,\"low\":-2}"));

  CHECK(!has(json, "\"drive\":{"));
  s.drive.state = DriveLink::State::Off;
  std::strcpy(s.drive.account, "a@example.com");
  CHECK(has(status_of(s, settings), "\"drive\":{\"state\":\"off\"}"));
  s.drive.state = DriveLink::State::On;
  CHECK(has(status_of(s, settings), "\"drive\":{\"state\":\"on\",\"account\":\"a@example.com\"}"));
  s.drive.state = DriveLink::State::Expired;
  std::strcpy(s.drive.folder, "1abc"), std::strcpy(s.drive.folder_name, "Gita \"al lago\"");
  CHECK(has(status_of(s, settings), "\"drive\":{\"state\":\"expired\",\"account\":\"a@example.com\",\"folder\":\"Gita \\\"al lago\\\"\",\"id\":\"1abc\"}"));
  s.drive_photos = 12;
  CHECK(has(status_of(s, settings), "\"photos\":12}"));
  s.drive_checked = 1798840000, s.drive_ready = 3;
  CHECK(has(status_of(s, settings), "\"photos\":12,\"ready\":3,\"checked\":1798840000000}"));
  s.drive_checking = true;
  CHECK(has(status_of(s, settings), "\"checking\":true,\"photos\":12"));

  const FolderName folders[] = {{"2025"}, {"2025/mare"}};
  Buffer<char> list;
  CHECK(write_folders(folders, 2, list) && std::string(list.data()) == "[\"2025\",\"2025/mare\"]");
  CHECK(write_folders(folders, 0, list) && std::string(list.data()) == "[]");
}

static void test_details() {
  WebDetails d;
  d.board = "ProS3-D \"7.3\"", d.chip = "ESP32-S3", d.version = "2.0.0", d.started = "power";
  d.revision = 2, d.cores = 2, d.mhz = 240;
  d.ram = 320, d.ram_free = 180, d.ram_least = 120, d.flash = 16384;
  Buffer<char> out;
  CHECK(write_details(d, out));
  std::string json = out.data();
  for (const char *part : {"\"board\":\"ProS3-D \\\"7.3\\\"\"", "\"revision\":\"0.2\"", "\"ram\":{\"total\":327680,\"free\":184320,\"least\":122880}",
                           "\"flash\":16777216", "\"started\":\"power\"", "\"faults\":0"})
    CHECK_MSG(has(json, part), "%s in %s", part, json.c_str());
  CHECK(!has(json, "psram") && !has(json, "\"card\"") && !has(json, "\"wifi\"") && !has(json, "millivolts") && !has(json, "celsius"));
  d.psram = 8192, d.psram_free = 7000, d.celsius = 41, d.millivolts = 4110, d.dbm = -61, d.channel = 6, d.revision = 101;
  std::strcpy(d.address, "192.168.1.5");
  d.card = true, d.card_type = "SDXC", d.card_format = "exFAT", d.card_bus = "SDMMC", d.card_size = 64000000000, d.card_free = 1000, d.card_khz = 40000;
  CHECK(write_details(d, out));
  json = out.data();
  for (const char *part : {"\"psram\":{\"total\":8388608", "\"revision\":\"1.1\"", "\"celsius\":41", "\"millivolts\":4110",
                           "\"card\":{\"type\":\"SDXC\",\"format\":\"exFAT\",\"bus\":\"SDMMC\",\"khz\":40000,\"total\":64000000000,\"free\":1000}",
                           "\"wifi\":{\"dbm\":-61,\"channel\":6,\"address\":\"192.168.1.5\"}"})
    CHECK_MSG(has(json, part), "%s in %s", part, json.c_str());
}

static void test_networks() {
  FoundNetwork found[] = {{"Casa", -80, false}, {"", -40, false}, {"Ospiti", -60, true}, {"Casa", -50, false}, {"Bar \"Sport\"", -70, false}};
  const int count = tidy_networks(found, 5);
  CHECK(count == 3 && !std::strcmp(found[0].name, "Casa") && found[0].dbm == -50 && !std::strcmp(found[1].name, "Ospiti"));
  Buffer<char> json;
  CHECK(write_networks(found, count, json));
  CHECK(std::string(json.data()) == "[{\"name\":\"Casa\",\"bars\":3,\"open\":false},{\"name\":\"Ospiti\",\"bars\":3,\"open\":true},"
                                    "{\"name\":\"Bar \\\"Sport\\\"\",\"bars\":2,\"open\":false}]");
  CHECK(tidy_networks(found, 0) == 0 && write_networks(found, 0, json) && std::string(json.data()) == "[]");
  CHECK(wifi_bars(-30) == 3 && wifi_bars(-90) == 1);
  CHECK(write_joining(Joining::WrongPassword, "Casa", json) && std::string(json.data()) == "{\"state\":\"wrong\",\"network\":\"Casa\"}");
}

static bool join(const std::string &json, JoinRequest &request) { return read_join(json.data(), json.size(), request); }

static void test_requests() {
  JoinRequest r;
  CHECK(join("{\"network\":\"Casa\",\"password\":\"12345678\"}", r) && !std::strcmp(r.network, "Casa") && !std::strcmp(r.password, "12345678"));
  CHECK(join("{\"network\":\"Ospiti\"}", r) && !*r.password);
  CHECK(join("{\"network\":\"Ospiti\",\"password\":\"\"}", r));
  CHECK(join("{\"network\":\"" + std::string(32, 'n') + "\",\"password\":\"" + std::string(64, 'a') + "\"}", r) && std::strlen(r.password) == 64);
  const JoinRequest before = r;
  for (const std::string &bad : {std::string(""), std::string("[]"), std::string("{\"network\":"), std::string("{\"password\":\"12345678\"}"),
                                 std::string("{\"network\":\"\"}"), std::string("{\"network\":7}"), std::string("{\"network\":\"a\",\"password\":\"short\"}"),
                                 std::string("{\"network\":\"a\",\"password\":12345678}"), std::string("{\"network\":\"a\\u0000b\"}"),
                                 "{\"network\":\"" + std::string(33, 'n') + "\"}", "{\"network\":\"a\",\"password\":\"" + std::string(65, 'a') + "\"}",
                                 "{\"network\":\"a\",\"more\":\"" + std::string(2000, 'x') + "\"}"})
    CHECK_MSG(!join(bad, r) && !std::strcmp(r.network, before.network), "%s", bad.c_str());

  const std::string json = "{\"home\":true,\"time\":1767273000,\"code\":\"482 913\"}";
  bool flag = false;
  int64_t number = 0;
  char text[8] = "", small[4] = "";
  CHECK(read_flag(json.data(), json.size(), "home", flag) && flag && !read_flag(json.data(), json.size(), "time", flag) && flag);
  CHECK(read_number(json.data(), json.size(), "time", number) && number == 1767273000 && !read_number(json.data(), json.size(), "none", number));
  CHECK(read_text(json.data(), json.size(), "code", text, sizeof(text)) && !std::strcmp(text, "482 913"));
  CHECK(!read_text(json.data(), json.size(), "code", small, sizeof(small)) && !*small && !read_text(json.data(), json.size(), "home", text, sizeof(text)));
}

static void test_photos() {
  PhotoListWriter list;
  CHECK(list.finish() && std::string(list.text(), list.length()) == "[]");
  PhotoListWriter two;
  two.add({"mare \"bello\".jpg", 1234, 1767222000, Status::Ok});
  two.add({"a/b.heic", 5, 0, Status::UnsupportedPhoto});
  CHECK(two.finish());
  const std::string text(two.text(), two.length());
  CHECK_MSG(text == "[{\"path\":\"mare \\\"bello\\\".jpg\",\"bytes\":1234,\"changed\":1767222000},\n"
                    "{\"path\":\"a/b.heic\",\"bytes\":5,\"changed\":0,\"problem\":\"format\"}]", "%s", text.c_str());
  PhotoListWriter many;
  for (int i = 0; i < 2000; i++)
    many.add({"some folder/PXL_20250814_101112131.jpg", size_t(i), i, Status::BadPhoto});
  CHECK(many.finish() && many.length() > 100000 && many.text()[many.length() - 1] == ']');

  PhotoOwn own;
  const auto read = [&](const std::string &json) { return read_own(json.data(), json.size(), own); };
  CHECK(read("{\"brightness\":2.5,\"saturation\":0,\"fit\":\"whole\"}").ok);
  CHECK(own.brightness == 2.5f && own.contrast == PhotoOwn::kSame && own.saturation == 0 && own.fit == PhotoOwn::Fit::Whole);
  Buffer<char> json;
  CHECK(write_own(own, json) && !std::strcmp(json.data(), "{\"brightness\":2.5,\"saturation\":0,\"fit\":\"whole\"}"));
  CHECK(read("{}").ok && own.brightness == 2.5f && read("{\"brightness\":null,\"saturation\":null,\"fit\":null}").ok && own == PhotoOwn{});
  CHECK(write_own(own, json) && !std::strcmp(json.data(), "{}"));
  for (const char *bad : {"{\"brightness\":50}", "{\"contrast\":\"high\"}", "{\"fit\":\"round\"}", "{\"fit\":3}"})
    CHECK(read(bad).readable && !read(bad).ok && own == PhotoOwn{});
  CHECK(!read("[1]").readable && !read("").readable && !read("{\"fit\"").readable);
  CHECK(read("{\"dithering\":\"stucki\",\"dithering_strength\":0.7,\"with\":\"x.jpg\",\"second\":true}").ok);
  CHECK(own.dither == int(Dither::Stucki) && own.strength == 0.7f && !*own.with && !own.second);
  std::strcpy(own.with, "sea/b.jpg"), own.second = true;
  CHECK(write_own(own, json) &&
        !std::strcmp(json.data(), "{\"dithering\":\"stucki\",\"dithering_strength\":0.7,\"with\":\"sea/b.jpg\",\"second\":true}"));
  for (const char *bad : {"{\"dithering\":\"round\"}", "{\"dithering\":2}", "{\"dithering_strength\":1.5}"})
    CHECK(!read(bad).ok && own.dither == int(Dither::Stucki) && own.strength == 0.7f);
  CHECK(read("{\"dithering\":null,\"dithering_strength\":null}").ok && own.dither == PhotoOwn::kSameDither && own.strength == PhotoOwn::kSame);

  const Size sizes[] = {{4000, 3000}, {}, {480, 800}};
  CHECK(write_sizes(sizes, 3, json) && !std::strcmp(json.data(), "[[4000,3000],null,[480,800]]"));

  std::string paths;
  const auto use = [](void *to, const char *path) { *static_cast<std::string *>(to) += std::string(path) + "|"; };
  const std::string good = "{\"photos\":[\"a/b.jpg\",5,\"c.jpg\"]}", wrong = "{\"photos\":\"a.jpg\"}";
  CHECK(read_paths(good.data(), good.size(), &paths, use) && paths == "a/b.jpg|c.jpg|");
  CHECK(!read_paths(wrong.data(), wrong.size(), &paths, use) && !read_paths("{", 1, &paths, use));
}

int main() {
  test_details();
  test_photos();
  test_names();
  test_local_name();
  test_code();
  test_sessions();
  test_status();
  test_networks();
  test_requests();
  return test_result();
}
