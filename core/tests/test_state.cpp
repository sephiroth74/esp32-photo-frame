#include "photoframe/pfr.h"
#include "photoframe/state.h"
#include "test_util.h"
#include <unistd.h>

using namespace pf;

static const Panel &kPanel = *find_panel("GDEP073E01");
static const char kFile[] = "test_state.bin", kPhoto[] = "test_state.pfr1", kTemporary[] = "test_state.tmp";

static void write(const std::vector<uint8_t> &data) {
  FILE *f = std::fopen(kFile, "wb");
  std::fwrite(data.data(), 1, data.size(), f);
  std::fclose(f);
}

static SavedState example() {
  SavedState s;
  s.flow.shown = Screen::Problem;
  s.flow.problem = Problem::CardMissing;
  s.flow.configured = true;
  s.flow.failures = 200;
  s.flow.failing = Problem::DriveLogin;
  s.flow.has_photo = true;
  s.flow.shown_link = Link::HotspotHomeLost;
  s.flow.crashes = 2;
  s.flow.photo_left = 0x89ABCDEF;
  s.position.round = 0xFEDCBA98;
  s.position.partner = 0x0123456789ABCDEF;
  std::strcpy(s.position.path, "vacanze/città/foto 1.jpg");
  s.labels.first = label_for(s.position.path, {2025, 8, 14, 0});
  s.labels.second = label_for("mare.jpg", {});
  s.labels.second.drawn = kNameDrawn;
  std::strcpy(s.shown.first, "another/chosen one.jpg");
  std::strcpy(s.shown.second, "mare.jpg");
  std::strcpy(s.code, "482913");
  s.address = 0x5701A8C0;
  return s;
}

static void test_round_trip() {
  unlink(kFile);
  SavedState read = example();
  CHECK(!load_state(kFile, read) && read == example()); // missing: nothing changes

  CHECK(save_state(kFile, example()));
  read = {};
  CHECK(load_state(kFile, read) && read == example());
  CHECK(read.flow.shown_link == Link::HotspotHomeLost && read.flow.crashes == 2 && !read.flow.home_wifi && !read.working);

  // The second time it replaces the first. Each yes or no is in its own place.
  for (bool FlowState::*flag : {&FlowState::configured, &FlowState::home_wifi, &FlowState::has_photo}) {
    SavedState one;
    one.flow.*flag = true;
    CHECK(save_state(kFile, one) && load_state(kFile, read) && read == one);
  }
  SavedState one;
  one.working = true;
  CHECK(save_state(kFile, one) && load_state(kFile, read) && read == one && !*read.position.path);

  SavedState longest;
  std::memset(longest.position.path, 'x', PhotoPosition::kMostPath - 1);
  std::memset(longest.shown.first, 'v', PhotoPosition::kMostPath - 1);
  std::memset(longest.shown.second, 'w', PhotoPosition::kMostPath - 1);
  std::memset(longest.labels.first.name, 'y', PhotoLabel::kMostName - 1);
  std::memset(longest.labels.second.name, 'z', PhotoLabel::kMostName - 1);
  CHECK(save_state(kFile, longest) && load_state(kFile, read) && read == longest);
  CHECK(!save_state("no such folder/state.bin", one));
}

// An update must not lose the state: the first setup would start again.
static void test_version_4() {
  const auto add = [](std::vector<uint8_t> &to, const char *text) { to.insert(to.end(), text, text + std::strlen(text)); };
  std::vector<uint8_t> old = {4, uint8_t(Screen::Photo), 0, 1, 1, 0, 0, 1, 0, 0, 0, 7, 0, 0, 0, 8, 0, 0, 0, 9, 0, 0, 0};
  add(old, "482913");
  old.insert(old.end(), {1, 2, 3, 4});
  old.insert(old.end(), {0xE9, 7, 8, 14, 3}); // 2025
  add(old, "sea");
  old.insert(old.end(), {0, 0, 0, 0, 0});
  add(old, "2025/sea.jpg");
  const uint32_t crc = crc32(old.data(), old.size());
  for (int i = 0; i < 4; i++)
    old.push_back(uint8_t(crc >> (8 * i)));
  write(old);
  SavedState read;
  CHECK(load_state(kFile, read) && read.flow.configured && read.flow.home_wifi && read.flow.has_photo && read.position.round == 7);
  CHECK(read.position.partner == (9ull << 32 | 8) && !std::strcmp(read.code, "482913") && read.address == 0x04030201);
  CHECK((read.labels.first.taken == Date{2025, 8, 14, 0}) && !std::strcmp(read.labels.first.name, "sea") && read.labels.second.empty());
  CHECK(!std::strcmp(read.position.path, "2025/sea.jpg") && !std::strcmp(read.shown.first, "2025/sea.jpg") && !*read.shown.second);
  SavedState again;
  CHECK(save_state(kFile, read) && load_state(kFile, again) && again == read);
}

// The same, without what is left to the next photo.
static void test_version_5() {
  CHECK(save_state(kFile, example()));
  std::vector<uint8_t> old = read_file(kFile);
  old.resize(old.size() - 8);
  old[0] = 5;
  const uint32_t crc = crc32(old.data(), old.size());
  for (int i = 0; i < 4; i++)
    old.push_back(uint8_t(crc >> (8 * i)));
  write(old);
  SavedState read, expected = example();
  expected.flow.photo_left = 0;
  CHECK(load_state(kFile, read) && read == expected);
}

static void test_damaged() {
  CHECK(save_state(kFile, example()));
  const std::vector<uint8_t> good = read_file(kFile);
  SavedState read;
  for (size_t i = 0; i < good.size(); i++) { // any byte
    std::vector<uint8_t> bad = good;
    bad[i] ^= 0x10;
    write(bad);
    CHECK(!load_state(kFile, read));
  }
  for (size_t length = 0; length < good.size(); length++) { // cut anywhere
    write({good.begin(), good.begin() + length});
    CHECK(!load_state(kFile, read));
  }
  std::vector<uint8_t> bad = good;
  bad.resize(5000, 'x');
  write(bad);
  CHECK(!load_state(kFile, read) && read == SavedState{});

  // Written by a version with other screens: the CRC is right, the values are not.
  for (const size_t at : {1, 2, 6, 9}) {
    bad = good;
    bad[at] = 99;
    const size_t bytes = bad.size() - 4;
    const uint32_t crc = crc32(bad.data(), bytes);
    for (int i = 0; i < 4; i++)
      bad[bytes + i] = uint8_t(crc >> (8 * i));
    write(bad);
    CHECK(!load_state(kFile, read));
  }
  // The same with the length of a name, longer than the file.
  for (const uint8_t length : {90, 200}) {
    bad = good;
    bad[33 + 5] = length;
    const size_t bytes = bad.size() - 4;
    const uint32_t crc = crc32(bad.data(), bytes);
    for (int i = 0; i < 4; i++)
      bad[bytes + i] = uint8_t(crc >> (8 * i));
    write(bad);
    CHECK(!load_state(kFile, read));
  }
  unlink(kFile);
}

// The copy of the current photo, next to the state.
static void test_photo() {
  Frame frame, read;
  CHECK(frame.create(kPanel) == Status::Ok);
  for (int y = 0; y < frame.height(); y++)
    for (int x = 0; x < frame.width(); x++)
      frame.set(x, y, uint8_t((x / 50 + y / 50) % 4));
  PfrHeader header = pfr_header_for(frame, 1);
  header.origin = 77;
  CHECK(pfr_save(kTemporary, kPhoto, frame, header) && access(kTemporary, F_OK) != 0);
  const auto load = [&](const Panel &panel, uint32_t origin) {
    FileReader file;
    CHECK(file.open(kPhoto) == Status::Ok);
    return pfr_load(file, panel, origin, read);
  };
  CHECK(load(kPanel, 0) == Status::Ok && read.bytes() == frame.bytes());
  CHECK(std::memcmp(read.data(), frame.data(), frame.bytes()) == 0);
  CHECK(load(kPanel, 77) == Status::Ok && load(kPanel, 78) == Status::BadHeader);
  CHECK(load(*find_panel("GDEY075T7"), 0) == Status::WrongPanel);
  CHECK(truncate(kPhoto, 1000) == 0 && load(kPanel, 0) == Status::Truncated);
  unlink(kPhoto);
}

int main() {
  test_round_trip();
  test_version_4();
  test_version_5();
  test_damaged();
  test_photo();
  return test_result();
}
