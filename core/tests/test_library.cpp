// The photos of a folder, on the disk of the computer.
#include "photoframe/exif.h"
#include "photoframe/library.h"
#include "photoframe/png.h"
#include "photoframe/progressive.h"
#include "test_util.h"
#include <algorithm>
#include <dirent.h>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

using namespace pf;
using Result = Library::Result;

static int g_converted = 0;

static Status convert(Reader &file, const Panel &panel, const RenderOptions &options, Frame &frame) {
  g_converted++;
  return is_png(file) ? render_png(file, panel, options, frame) : render_progressive(file, panel, options, frame);
}

static Status convert_without_memory(Reader &, const Panel &, const RenderOptions &, Frame &) {
  g_converted++;
  return Status::OutOfMemory;
}

// Everything inside a folder, folders after their content.
static void walk(const std::string &path, std::vector<std::string> &found) {
  DIR *folder = opendir(path.c_str());
  if (!folder)
    return;
  while (const dirent *entry = readdir(folder)) {
    const std::string name = entry->d_name;
    if (name == "." || name == "..")
      continue;
    walk(path + "/" + name, found);
    found.push_back(path + "/" + name);
  }
  closedir(folder);
}

struct Folder {
  std::string root;
  Folder() {
    char name[] = "/tmp/photoframe-test-XXXXXX";
    root = mkdtemp(name);
  }
  ~Folder() {
    std::vector<std::string> all;
    walk(root, all);
    all.push_back(root);
    for (const std::string &each : all)
      if (std::remove(each.c_str()) != 0)
        std::printf("  %s is still there\n", each.c_str());
  }
  std::string path(const std::string &name) const { return root + "/" + name; }
  void write(const std::string &name, const std::vector<uint8_t> &data, long time = 1700000000) const {
    for (size_t slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1))
      mkdir(path(name.substr(0, slash)).c_str(), 0777);
    if (FILE *f = std::fopen(path(name).c_str(), "wb")) {
      std::fwrite(data.data(), 1, data.size(), f);
      std::fclose(f);
    }
    const utimbuf times = {time, time};
    utime(path(name).c_str(), &times);
  }
  // Files in the copies, with their path.
  std::vector<std::string> copies(const std::string &extension) const {
    std::vector<std::string> all, found;
    walk(root + "/.photoframe", all);
    for (const std::string &each : all)
      if (each.size() >= extension.size() && each.compare(each.size() - extension.size(), extension.size(), extension) == 0)
        found.push_back(each);
    return found;
  }
};

static const std::vector<uint8_t> &photo() {
  static const std::vector<uint8_t> data = read_file(TEST_DATA "/jpeg/half-color.jpg");
  return data;
}

static Library::Config config(const Folder &folder) {
  Library::Config c;
  c.folder = folder.root.c_str();
  c.panel = find_panel("GDEP073E01");
  c.options = suggested_options(*c.panel);
  c.convert = convert;
  return c;
}

static void test_empty() {
  Folder folder;
  Library library(config(folder));
  PhotoPosition position;
  Frame frame;
  CHECK(library.next(position, frame) == Result::NoPhotos);
  folder.write("notes.txt", {1, 2, 3});
  folder.write("._hidden.jpg", photo());
  folder.write(".Trashes/deleted.jpg", photo());
  CHECK(library.next(position, frame) == Result::NoPhotos);
  folder.write("new/IMG_1.HEIC", {1, 2, 3});
  CHECK(library.next(position, frame) == Result::NoneReadable);
  CHECK(folder.copies("").empty()); // nothing is written without a reason

  Library::Config missing = config(folder);
  const std::string nowhere = folder.path("missing");
  missing.folder = nowhere.c_str();
  CHECK(Library(missing).next(position, frame) == Result::Failed);
}

static void test_rounds() {
  Folder folder;
  const std::set<std::string> names = {"a.jpg", "b.JPG", "c.jpeg", "summer/a.jpg", "summer/sea/d.jpg", "Città è bella.jpg", "e.Jpeg"};
  for (const std::string &name : names)
    folder.write(name, photo());
  folder.write("summer/._a.jpg", {0});
  PhotoPosition position;
  Frame frame;
  std::string last;
  std::set<std::string> seen;
  std::map<uint32_t, std::string> orders;
  std::map<uint32_t, std::set<std::string>> rounds;
  g_converted = 0;
  for (int i = 0; i < 100; i++) {
    Library library(config(folder)); // the frame restarts every time: only the position is kept
    CHECK(library.next(position, frame) == Result::Shown);
    CHECK(library.photos() == names.size());
    const bool is_new = seen.insert(position.path).second;
    CHECK(library.outcome().known == !is_new && library.outcome().saved == is_new);
    CHECK_MSG(last != position.path, "%s twice in a row", position.path);
    last = position.path;
    CHECK_MSG(rounds[position.round].insert(last).second, "%s twice in round %u", position.path, unsigned(position.round));
    orders[position.round] += last + "|";
  }
  CHECK(rounds[0] == names);
  // At most one photo is missing from a round: the one that had just ended the previous one.
  for (const auto &[round, shown] : rounds)
    CHECK_MSG(shown.size() + 1 >= names.size() || round == position.round, "round %u: %d photos", unsigned(round), int(shown.size()));
  std::set<std::string> different;
  for (const auto &[round, order] : orders)
    different.insert(order);
  CHECK(different.size() == orders.size() && orders.size() >= 14);
  CHECK_MSG(g_converted == int(names.size()), "%d conversions", g_converted);
  CHECK(folder.copies(".pfr1").size() == names.size() && folder.copies(".tmp").empty());

  // A single photo is shown again and again.
  Folder alone;
  alone.write("only.jpg", photo());
  PhotoPosition there;
  for (int i = 0; i < 3; i++) {
    CHECK(Library(config(alone)).next(there, frame) == Result::Shown);
    CHECK(std::string(there.path) == "only.jpg");
  }
}

static void test_names() {
  Folder folder;
  const char *const order[] = {"9.jpg", "10.jpg", "010.jpg", "IMG_2.jpg", "img_10.jpg", "IMG_10b.jpg", "trip/1.jpg", "Trip2.jpg"};
  for (const char *name : order)
    folder.write(name, photo());
  Library::Config c = config(folder);
  c.order = PhotoOrder::Name;
  Library library(c);
  PhotoPosition position;
  Frame frame;
  std::string found;
  for (int i = 0; i < 16; i++) {
    CHECK(library.next(position, frame) == Result::Shown);
    found += std::string(position.path) + " ";
  }
  const std::string expected = "9.jpg 010.jpg 10.jpg IMG_2.jpg img_10.jpg IMG_10b.jpg trip/1.jpg Trip2.jpg ";
  CHECK_MSG(found == expected + expected, "%s", found.c_str());

  // The photo reached was deleted, and another one added after it.
  std::strcpy(position.path, "img_10.jpg");
  unlink(folder.path("img_10.jpg").c_str());
  folder.write("IMG_10a.jpg", photo());
  CHECK(library.next(position, frame) == Result::Shown && std::string(position.path) == "IMG_10a.jpg");
}

static void test_copies() {
  Folder folder;
  folder.write("a.jpg", photo());
  Library::Config c = config(folder);
  PhotoPosition position;
  Frame frame;
  g_converted = 0;
  const auto show = [&] {
    Library library(c);
    CHECK(library.next(position, frame) == Result::Shown);
    return crc32(frame.data(), frame.bytes());
  };
  const uint32_t first = show();
  CHECK(show() == first && g_converted == 1);

  // The copy is a normal .pfr1, and the photo has not been touched.
  const std::vector<std::string> copies = folder.copies(".pfr1");
  CHECK(copies.size() == 1);
  const std::vector<uint8_t> copy = read_file(copies[0]);
  PfrHeader header;
  CHECK(pfr_read_header(copy.data(), copy.size(), header) == Status::Ok);
  CHECK(header.fits(*c.panel) && header.origin != 0 && header.file_size() == copy.size());
  CHECK(read_file(folder.path("a.jpg")) == photo());

  // Everything that changes the result.
  folder.write("a.jpg", photo(), 1700000002);
  show();
  CHECK(g_converted == 2);
  folder.write("a.jpg", read_file(TEST_DATA "/jpeg/gray.jpg"), 1700000002);
  CHECK(show() != first && g_converted == 3);
  c.options.brightness = 1.5f;
  show();
  CHECK(g_converted == 4);
  c.options.rotation = 1;
  show();
  CHECK(g_converted == 5);
  c.options.whole_if_turned = true;
  show();
  CHECK(g_converted == 6);
  c.options.palette = c.panel->measured;
  const uint32_t measured = show();
  CHECK(g_converted == 7);
  CHECK(show() == measured && g_converted == 7);
  CHECK(folder.copies(".pfr1").size() == 1);

  // A damaged copy, or one cut short.
  std::vector<uint8_t> damaged = read_file(copies[0]);
  damaged[5000] ^= 0x11;
  folder.write(copies[0].substr(folder.root.size() + 1), damaged);
  CHECK(show() == measured && g_converted == 8);
  damaged = read_file(copies[0]);
  damaged.resize(100000);
  folder.write(copies[0].substr(folder.root.size() + 1), damaged);
  CHECK(show() == measured && g_converted == 9);

  // Copies not wanted, or not possible: the photo is shown all the same.
  Folder plain;
  plain.write("a.jpg", photo());
  Library::Config without = config(plain);
  without.keep_copies = false;
  Library library(without);
  CHECK(library.next(position, frame) == Result::Shown && !library.outcome().saved && plain.copies("").empty());
  plain.write(".photoframe", {1}); // a file takes the place of the folder
  without.keep_copies = true;
  Library blocked(without);
  CHECK(blocked.next(position, frame) == Result::Shown && !blocked.outcome().saved && !blocked.outcome().known);
}

// A file with only the header of a JPEG, which is enough to choose the pairs. The ink replaces the picture.
static std::vector<uint8_t> header(int w, int h, uint8_t ink, uint8_t orientation = 1) {
  return {0xFF, 0xD8, 0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', '*', 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0,
          orientation, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xC0, 0, 17, 8, uint8_t(h >> 8), uint8_t(h), uint8_t(w >> 8), uint8_t(w), 3, ink};
}

static std::string g_log; // ink and area of every conversion
static Status fill(Reader &file, const Panel &panel, const RenderOptions &options, Frame &frame) {
  g_converted++;
  PhotoInfo info;
  CHECK(read_info(file, info) && file.seek(file.size() - 1));
  uint8_t ink = 0;
  CHECK(file.read(&ink, 1) == 1);
  if (ink > kGreen)
    return Status::BadPhoto;
  RenderOptions upright = options;
  upright.exif = info.orientation;
  const Rect area = photo_area(panel, info.stored, upright);
  for (int y = area.y; y < area.y + area.h; y++)
    for (int x = area.x; x < area.x + area.w; x++) {
      const Point p = to_native({x, y}, panel.native(), options.rotation);
      frame.set(p.x, p.y, ink);
    }
  char line[60];
  std::snprintf(line, sizeof(line), "%d:%d,%d,%d,%d ", ink, area.x, area.y, area.w, area.h);
  g_log += line;
  return Status::Ok;
}

static Library::Config pairs_config(const Folder &folder, bool portrait = true) {
  Library::Config c = config(folder);
  c.options.rotation = rotation_for(*c.panel, portrait);
  c.options.whole_if_turned = true;
  c.pairs = true;
  c.order = PhotoOrder::Name;
  c.convert = fill;
  return c;
}

static uint8_t ink_at(const Frame &frame, const Library::Config &c, int x, int y) {
  const Point p = to_native({x, y}, c.panel->native(), c.options.rotation);
  return frame.get(p.x, p.y);
}

static void test_pairs() {
  Folder folder;
  folder.write("1 wide.jpg", header(400, 300, kRed));
  folder.write("2 tall.jpg", header(300, 400, kBlack));
  folder.write("3 ready.pfr1", {1, 2, 3}); // never in a pair, and here it cannot even be opened
  folder.write("4 square.jpg", header(300, 300, kBlack));
  folder.write("5 wide because turned.jpg", header(300, 400, kBlue, 6));
  folder.write("6 tall because turned.jpg", header(400, 300, kBlack, 8));
  folder.write("7 wide.jpg", header(500, 300, kGreen));
  Library::Config c = pairs_config(folder);
  PhotoPosition position;
  Frame frame;
  std::string shown;
  const auto next = [&] {
    Library library(c);
    CHECK(library.next(position, frame) == Result::Shown);
    shown += std::string(1, position.path[0]) + (library.outcome().pair ? "+" : "") + (library.outcome().known ? "k " : " ");
  };
  g_log.clear();
  next();
  // The first above, the other below, and 2 mm of white between them.
  CHECK(g_log == "5:0,405,480,395 3:0,0,480,395 ");
  CHECK(ink_at(frame, c, 240, 200) == kRed && ink_at(frame, c, 240, 600) == kBlue && ink_at(frame, c, 240, 400) == kWhite);
  CHECK(position.partner == Library::fingerprint("5 wide because turned.jpg"));
  PhotoPosition pair = position;
  for (int i = 0; i < 9; i++)
    next();
  // 5 is skipped because it was with 1, and 7 is left alone. From the second round everything is ready.
  CHECK_MSG(shown == "1+ 2 4 6 7 1+k 2k 4k 6k 7k ", "%s", shown.c_str());
  CHECK(ink_at(frame, c, 240, 400) == kGreen && ink_at(frame, c, 240, 20) == kWhite); // whole

  // Shown again, for example after RST: the same two.
  Library again(c);
  CHECK(again.load(pair, frame) == Status::Ok && again.outcome().pair && again.outcome().known);
  CHECK(ink_at(frame, c, 240, 600) == kBlue);

  // The other photo changes, or disappears: the copy is no longer good.
  folder.write("5 wide because turned.jpg", header(300, 400, kYellow, 6), 1700000050);
  CHECK(again.load(pair, frame) == Status::Ok && again.outcome().converted && ink_at(frame, c, 240, 600) == kYellow);
  CHECK(pair.partner == Library::fingerprint("5 wide because turned.jpg"));

  // A new photo between the two: 5 is already waiting to be skipped, so this one is alone.
  position = pair;
  folder.write("3 new.jpg", header(400, 300, kBlack));
  CHECK(again.load(position, frame) == Status::Ok && position == pair && again.outcome().known);
  shown.clear();
  for (int i = 0; i < 5; i++)
    next();
  CHECK_MSG(shown == "2k 3 4k 6k 7k ", "%s", shown.c_str());
  unlink(folder.path("3 new.jpg").c_str());

  unlink(folder.path("5 wide because turned.jpg").c_str());
  CHECK(again.load(pair, frame) == Status::Ok && again.outcome().pair && ink_at(frame, c, 240, 600) == kGreen);
  CHECK(pair.partner == Library::fingerprint("7 wide.jpg"));
  position = {};
  CHECK(again.next(position, frame) == Result::Shown && again.outcome().pair && ink_at(frame, c, 240, 600) == kGreen);

  // Without pairs the same photo is whole, and the one that was skipped is no longer skipped.
  c.pairs = false;
  position = {}, shown.clear();
  for (int i = 0; i < 5; i++)
    next();
  CHECK_MSG(shown == "1 2k 4k 6k 7k ", "%s", shown.c_str());

  // On a landscape frame the pairs are made by the other photos, side by side.
  c = pairs_config(folder, false);
  position = {}, shown.clear(), g_log.clear();
  for (int i = 0; i < 4; i++)
    next();
  CHECK_MSG(shown == "1 2+ 4 7 ", "%s", shown.c_str());
  CHECK(g_log.find("0:405,0,395,480 0:0,0,395,480 ") != std::string::npos);
}

// With real photos: each one fills its half, as if the other were not there.
static void test_real_pair() {
  Folder folder;
  folder.write("a.jpg", photo());
  folder.write("b.jpg", read_file(TEST_DATA "/jpeg/rgb.jpg"));
  Library::Config c = pairs_config(folder);
  c.convert = convert;
  PhotoPosition position;
  Frame both, expected, copy;
  CHECK(Library(c).next(position, both) == Result::Shown && position.partner == Library::fingerprint("b.jpg"));
  CHECK(expected.create(*c.panel) == Status::Ok);
  const std::vector<uint8_t> files[] = {photo(), read_file(TEST_DATA "/jpeg/rgb.jpg")};
  for (int i = 1; i >= 0; i--) {
    RenderOptions half = c.options;
    half.dest = pair_slot(c.panel->viewer(half.rotation), i, pair_gap(*c.panel));
    MemoryReader source(files[i].data(), files[i].size());
    CHECK(render_progressive(source, *c.panel, half, expected) == Status::Ok);
  }
  CHECK(both.bytes() == expected.bytes() && !std::memcmp(both.data(), expected.data(), both.bytes()));
  Library library(c);
  CHECK(library.load(position, copy) == Status::Ok && library.outcome().known);
  CHECK(both.bytes() == copy.bytes() && !std::memcmp(both.data(), copy.data(), both.bytes()));
}

// Photos that cannot be opened: as the first of the pair, as the other one, and all the others.
static void test_damaged_pairs() {
  Folder folder;
  const uint8_t kDamaged = 99;
  folder.write("1.jpg", header(400, 300, kDamaged));
  folder.write("2.jpg", header(400, 300, kRed));
  folder.write("3.jpg", header(400, 300, kDamaged));
  folder.write("4.jpg", header(400, 300, kBlue));
  folder.write("5.jpg", header(400, 300, kGreen));
  for (char name = '6'; name <= '9'; name++)
    folder.write(std::string(1, name) + ".jpg", header(400, 300, kDamaged));
  const Library::Config c = pairs_config(folder);
  PhotoPosition position;
  Frame frame;
  Library library(c);
  g_converted = 0, g_log.clear();
  CHECK(library.next(position, frame) == Result::Shown && !std::strcmp(position.path, "2.jpg") && library.outcome().pair);
  CHECK(g_log.substr(0, 2) == "3:" || g_log.find("5:0,403") != std::string::npos);
  CHECK(ink_at(frame, c, 240, 200) == kRed && ink_at(frame, c, 240, 600) == kBlue);
  CHECK_MSG(g_converted == 5, "%d conversions", g_converted); // 2 and 1, damaged; 3, damaged; 4 and 2
  CHECK(folder.copies(".bad").size() == 2);
  // 5 is the last good one. After three attempts it stays alone, and the damaged ones are not tried again.
  CHECK(library.next(position, frame) == Result::Shown && !std::strcmp(position.path, "5.jpg") && !library.outcome().pair);
  CHECK(ink_at(frame, c, 240, 400) == kGreen && ink_at(frame, c, 240, 20) == kWhite);
  const int converted = g_converted;
  position = {};
  CHECK(library.next(position, frame) == Result::Shown && !std::strcmp(position.path, "2.jpg") && library.outcome().known);
  CHECK(library.next(position, frame) == Result::Shown && !std::strcmp(position.path, "5.jpg"));
  CHECK_MSG(g_converted <= converted + 1, "%d more conversions", g_converted - converted);
}

// Photos beyond the limits: no time is spent on them, nor on those that would go with them.
static void test_limits() {
  Folder folder;
  folder.write("1 large.jpg", header(4000, 3000, kRed));
  std::vector<uint8_t> heavy = header(400, 300, kRed);
  heavy.insert(heavy.end(), 5000, 0);
  folder.write("2 heavy.jpg", heavy);
  folder.write("3.jpg", header(400, 300, kBlue));
  folder.write("4 large.jpg", header(3000, 4000, kRed));
  folder.write("5.jpg", header(400, 300, kGreen));
  for (int i = 0; i < 15; i++) // more than those tried when they cannot be opened
    folder.write("6 large " + std::to_string(i) + ".jpg", header(4000, 3000, kRed));
  Library::Config c = pairs_config(folder);
  c.limits = {5000, 1000000};
  PhotoPosition position;
  Frame frame;
  Library library(c);
  g_converted = 0;
  for (int i = 0; i < 2; i++) {
    CHECK(library.next(position, frame) == Result::Shown && !std::strcmp(position.path, "3.jpg") && library.outcome().pair);
    CHECK(g_converted == 2 && ink_at(frame, c, 240, 600) == kGreen);
  }
  CHECK(folder.copies(".bad").empty());
  // With other limits they come back.
  c.limits = {};
  position = {};
  CHECK(Library(c).next(position, frame) == Result::Shown && !std::strcmp(position.path, "1 large.jpg"));
}

// Many rounds in both orders: every photo once, alone or in a pair.
static void test_pair_rounds() {
  for (const PhotoOrder order : {PhotoOrder::Random, PhotoOrder::Name})
    for (const int wide : {0, 1, 2, 5, 8}) {
      Folder folder;
      std::map<uint64_t, std::string> names;
      for (int i = 0; i < 12; i++) {
        const std::string name = "photo " + std::to_string(i) + ".jpg";
        folder.write(name, i % 12 < wide ? header(400, 300, kRed) : header(300, 400, kBlue));
        names[Library::fingerprint(name.c_str())] = name;
      }
      Library::Config c = pairs_config(folder);
      c.order = order;
      PhotoPosition position;
      Frame frame;
      std::map<uint32_t, std::multiset<std::string>> rounds;
      std::map<uint32_t, int> pairs;
      std::set<std::string> screen; // the photos on it
      for (int i = 0; i < 80; i++) {
        Library prepared(c), library(c);
        PhotoPosition before = position;
        CHECK(prepared.next(before, frame) == Result::Shown);
        CHECK(library.next(position, frame) == Result::Shown && library.outcome().known && position == before);
        // RST shows the same photos, and does not change what comes next.
        const uint32_t crc = crc32(frame.data(), frame.bytes());
        CHECK(library.load(before, frame) == Status::Ok && position == before && crc32(frame.data(), frame.bytes()) == crc);
        if (rounds.count(position.round) == 0)
          CHECK(screen.count(position.path) == 0); // a new round does not start from what was there
        screen = {position.path};
        rounds[position.round].insert(position.path);
        if (library.outcome().pair) {
          screen.insert(names[position.partner]);
          CHECK(names.count(position.partner) == 1 && names[position.partner] != position.path);
          rounds[position.round].insert(names[position.partner]);
          pairs[position.round]++;
        }
      }
      CHECK(rounds.size() > 5);
      for (const auto &[round, shown] : rounds) {
        int turned = 0;
        for (const std::string &name : shown) {
          CHECK_MSG(shown.count(name) == 1, "%s twice in round %u", name.c_str(), unsigned(round));
          turned += std::stoi(name.substr(6)) < wide;
        }
        // At most the photos of the last screen are missing. The others turned all make pairs, except for one if they are odd.
        if (round != position.round)
          CHECK_MSG(shown.size() >= (order == PhotoOrder::Name ? 12 : 10) && pairs[round] == turned / 2,
                    "round %u: %d photos, %d turned, %d pairs", unsigned(round), int(shown.size()), turned, pairs[round]);
      }
    }
}

// While the display refreshes, the frame converts the photo that comes after the one being shown.
static void test_in_advance() {
  for (const PhotoOrder order : {PhotoOrder::Random, PhotoOrder::Name}) {
    Folder folder;
    for (int i = 0; i < 6; i++)
      folder.write("photo " + std::to_string(i) + ".jpg", i == 3 ? std::vector<uint8_t>(900, 7) : photo()); // one is not a photo
    Library::Config config = ::config(folder);
    config.order = order;
    PhotoPosition position, prepared;
    Frame frame;
    CHECK(Library(config).next(position, frame) == Result::Shown);
    for (int i = 0; i < 30; i++) { // also from one round to the next
      prepared = position;
      Library before(config), after(config);
      CHECK(before.next(prepared, frame) == Result::Shown && before.outcome().converted != before.outcome().known);
      const int converted = g_converted;
      CHECK(after.next(position, frame) == Result::Shown && position == prepared);
      CHECK(after.outcome().known && !after.outcome().converted && g_converted == converted);
    }
    // The settings change in the meantime: what was prepared is not used.
    prepared = position;
    CHECK(Library(config).next(prepared, frame) == Result::Shown);
    config.options.brightness += 0.5f;
    Library changed(config);
    CHECK(changed.next(position, frame) == Result::Shown && position == prepared);
    CHECK(changed.outcome().converted && changed.outcome().saved && !changed.outcome().known);
  }
}

static void test_unused_copies() {
  Folder folder;
  for (int i = 0; i < 40; i++)
    folder.write("photo" + std::to_string(i) + ".jpg", photo());
  Library::Config c = config(folder);
  Library library(c);
  PhotoPosition position;
  Frame frame;
  for (int i = 0; i < 40; i++)
    CHECK(library.next(position, frame) == Result::Shown);
  CHECK(folder.copies(".pfr1").size() == 40);
  for (int i = 5; i < 40; i++)
    unlink(folder.path("photo" + std::to_string(i) + ".jpg").c_str());
  g_converted = 0;
  for (int i = 0; i < 200; i++)
    CHECK(library.next(position, frame) == Result::Shown);
  CHECK_MSG(folder.copies(".pfr1").size() == 5 && g_converted == 0, "%d copies, %d conversions", int(folder.copies(".pfr1").size()),
            g_converted);
}

static void test_unreadable() {
  Folder folder;
  std::vector<uint8_t> damaged = photo();
  damaged.resize(damaged.size() / 2);
  for (int i = 0; i < 12; i++)
    folder.write("bad" + std::to_string(i) + ".jpg", damaged);
  folder.write("good.jpg", photo());
  Library::Config c = config(folder);
  c.order = PhotoOrder::Name;
  PhotoPosition position;
  Frame frame;
  g_converted = 0;
  Library library(c);
  CHECK(library.next(position, frame) == Result::NoneReadable && g_converted == Library::kMostTries);
  CHECK(library.outcome().status == Status::Truncated);
  CHECK(library.next(position, frame) == Result::Shown && std::string(position.path) == "good.jpg" && g_converted == 13);
  // From now on they are skipped at once, all twelve of them.
  CHECK(library.next(position, frame) == Result::Shown && std::string(position.path) == "good.jpg" && g_converted == 13);
  CHECK(library.outcome().known);
  // Until the file changes.
  folder.write("bad3.jpg", photo());
  CHECK(library.next(position, frame) == Result::Shown && std::string(position.path) == "bad3.jpg" && g_converted == 14);
  unlink(folder.path("good.jpg").c_str());
  unlink(folder.path("bad3.jpg").c_str());
  CHECK(library.next(position, frame) == Result::NoneReadable && g_converted == 14);

  // When memory is missing it is not the fault of the photo.
  Folder other;
  other.write("a.jpg", photo());
  Library::Config small = config(other);
  small.convert = convert_without_memory;
  PhotoPosition there;
  CHECK(Library(small).next(there, frame) == Result::NoneReadable && other.copies(".bad").empty());
  small.convert = convert;
  CHECK(Library(small).next(there, frame) == Result::Shown);
}

// Date and name, when the photo is converted and when its copy is already there.
// What the page does with the photos.
static std::map<std::string, ListedPhoto> list(Library &library, bool &ok) {
  std::map<std::string, ListedPhoto> all;
  ok = library.list(&all, [](void *to, const ListedPhoto &photo) {
    (*static_cast<std::map<std::string, ListedPhoto> *>(to))[photo.path] = photo;
  });
  return all;
}

static void test_managing() {
  Folder folder;
  Library::Config c = pairs_config(folder);
  c.pairs = false;
  c.limits = {100 * 1024, 1000 * 1000};
  c.convert = [](Reader &file, const Panel &, const RenderOptions &, Frame &) {
    PhotoInfo info;
    g_converted++;
    return read_info(file, info) ? Status::Ok : Status::BadPhoto;
  };
  Library library(c);
  bool ok = false;
  CHECK(list(library, ok).empty() && ok);

  // New photos go in a folder of their own, and the kind comes from the content.
  char path[PhotoPosition::kMostPath] = "";
  const auto add = [&](const char *name, const std::vector<uint8_t> &data) { return library.add(name, data.data(), data.size(), path); };
  CHECK(add("PXL_1.jpg", photo()) == Status::Ok && !std::strcmp(path, "Photo Frame/PXL_1.jpg"));
  CHECK(read_file(folder.path(path).c_str()) == photo() && folder.copies(".tmp").empty());
  CHECK(add("PXL_1.jpeg", photo()) == Status::Ok && !std::strcmp(path, "Photo Frame/PXL_1.jpg")); // the same one again
  const std::vector<uint8_t> red = header(400, 300, kRed), tall = header(300, 400, kGreen);
  CHECK(add("PXL_1.png", red) == Status::Ok && !std::strcmp(path, "Photo Frame/PXL_1 2.jpg"));
  CHECK(add("../../a\\b:c*?.", red) == Status::Ok && !std::strcmp(path, "Photo Frame/a-b-c--.jpg"));
  CHECK(add(".. ", red) == Status::Ok && !std::strcmp(path, "Photo Frame/photo.jpg"));
  CHECK(add(".hidden.jpg", red) == Status::Ok && !std::strcmp(path, "Photo Frame/hidden.jpg"));
  CHECK(add((std::string(102, 'x') + "è.jpg").c_str(), red) == Status::Ok && path == "Photo Frame/" + std::string(102, 'x') + ".jpg");
  CHECK(add("text.jpg", {'h', 'e', 'l', 'l', 'o'}) == Status::BadPhoto && add("empty.jpg", {}) == Status::BadPhoto);
  CHECK(add("wide.jpg", header(2000, 1000, kRed)) == Status::PhotoTooLarge);
  Frame ready;
  Buffer<uint8_t> file;
  CHECK(ready.create(*c.panel) == Status::Ok && pfr_encode(ready, pfr_header_for(ready, 0), file));
  const std::vector<uint8_t> converted(file.data(), file.data() + file.size());
  CHECK(add("ready.jpg", converted) == Status::Ok && !std::strcmp(path, "Photo Frame/ready.pfr1"));
  CHECK(add("cut.pfr1", {converted.begin(), converted.end() - 10}) == Status::Truncated);
  CHECK(ready.create(8, 8, PixelFormat::Color4) == Status::Ok && pfr_encode(ready, pfr_header_for(ready, 0), file));
  CHECK(add("small.pfr1", {file.data(), file.data() + file.size()}) == Status::WrongPanel);

  // The list says what cannot be shown.
  folder.write("sea/IMG.HEIC", {1, 2, 3}, 1600000000);
  folder.write("sea/large.jpg", std::vector<uint8_t>(200 * 1024, 1));
  folder.write("sea/broken.jpg", {1, 2, 3});
  folder.write("sea/notes.txt", {1, 2, 3});
  Frame frame;
  PhotoPosition position;
  std::strcpy(position.path, "sea/broken.jpg");
  CHECK(library.load(position, frame) != Status::Ok);
  std::map<std::string, ListedPhoto> all = list(library, ok);
  CHECK_MSG(ok && all.size() == 10 && library.photos() == 10, "%d", int(all.size()));
  CHECK(all["sea/IMG.HEIC"].status == Status::UnsupportedPhoto && all["sea/IMG.HEIC"].changed == 1600000000 && all["sea/IMG.HEIC"].bytes == 3);
  CHECK(all["sea/large.jpg"].status == Status::PhotoTooLarge && all["Photo Frame/PXL_1.jpg"].status == Status::Ok);
  CHECK(all["sea/broken.jpg"].status == Status::BadPhoto || all["sea/broken.jpg"].status == Status::UnsupportedPhoto);
  c.inside = "sea";
  Library inside(c);
  CHECK(list(inside, ok).size() == 3 && ok);
  CHECK(inside.add("new.jpg", red.data(), red.size(), path) == Status::Ok && !std::strcmp(path, "sea/new.jpg"));
  c.inside = "not there";
  Library missing(c);
  CHECK(list(missing, ok).empty() && ok);

  // In the memory of the frame: without folders, and with shorter names. Only the photos on the display stay there.
  Folder memory;
  Library::Config small = config(memory);
  small.new_photos = "";
  small.longest_name = 50;
  Library sent(small);
  const std::string name(49, 'x');
  const std::vector<std::string> names = {name + ".jpg", name + " 2.jpg", name + " 3.jpg", name + " 4.jpg"};
  for (size_t i = 0; i < names.size(); i++) {
    std::vector<uint8_t> data = header(800, 600, 1);
    data.resize(data.size() + i); // another photo, not the same one again
    CHECK_MSG(sent.add((name + "è.jpg").c_str(), data.data(), data.size(), path) == Status::Ok && path == names[i], "%s", path);
  }
  PhotoOwn bright;
  bright.brightness = 2;
  CHECK(sent.set_own(names[0].c_str(), bright) && sent.set_own(names[3].c_str(), bright) && memory.copies(".own").size() == 2);
  PhotoPaths kept;
  std::strcpy(kept.first, names[3].c_str());
  std::strcpy(kept.second, names[1].c_str());
  sent.erase_others(kept);
  all = list(sent, ok);
  CHECK(all.size() == 2 && all.count(names[1]) && all.count(names[3]) && memory.copies(".own").size() == 1);
  sent.erase_others({});
  CHECK(list(sent, ok).empty() && ok && memory.copies(".own").empty());

  // Only photos can be deleted, and nothing outside the folder.
  CHECK(!library.erase("sea/notes.txt") && !library.erase("../x.jpg") && !library.erase("/etc/x.jpg") && !library.erase("sea/../x.jpg"));
  CHECK(!library.erase("sea//x.jpg") && !library.erase(".photoframe/x.jpg") && !library.erase("") && !library.erase("a\\b.jpg"));
  CHECK(!folder.copies(".bad").empty() && library.erase("sea/broken.jpg") && folder.copies(".bad").empty());
  CHECK(library.erase("sea/broken.jpg")); // already gone
  CHECK(library.erase("sea/IMG.HEIC") && library.erase("Photo Frame/ready.pfr1") && list(library, ok).size() == 8);

  // A photo adjusted by itself is converted in its own way, the others do not change.
  const auto load = [&](const char *which) {
    PhotoPosition at;
    std::strcpy(at.path, which);
    g_converted = 0;
    CHECK(library.load(at, frame) == Status::Ok);
    return g_converted;
  };
  const std::string one = "Photo Frame/PXL_1 2.jpg", other = "Photo Frame/photo.jpg";
  CHECK(load(one.c_str()) == 1 && load(other.c_str()) == 1 && load(one.c_str()) == 0);
  const PhotoOwn own = {3, PhotoOwn::kSame, 0, PhotoOwn::Fit::Crop};
  CHECK(library.own(one.c_str()) == PhotoOwn{} && library.set_own(one.c_str(), own) && library.own(one.c_str()) == own);
  CHECK(load(one.c_str()) == 1 && load(one.c_str()) == 0 && load(other.c_str()) == 0);
  CHECK(library.set_own(one.c_str(), {}) && library.own(one.c_str()) == PhotoOwn{} && folder.copies(".own").empty());
  CHECK(library.set_own(one.c_str(), {}) && load(one.c_str()) == 1); // the copy of before was replaced
  CHECK(!library.set_own("../x.jpg", own));
  CHECK(library.set_own(one.c_str(), own) && library.erase(one.c_str()) && folder.copies(".own").empty());

  // One that must be whole or cropped is never in a pair, neither first nor second.
  Folder wide;
  for (const char *name : {"1.jpg", "2.jpg", "3.jpg"})
    wide.write(name, header(400, 300, kRed));
  Library::Config p = pairs_config(wide);
  const auto pairs = [&] {
    std::string shown;
    PhotoPosition at;
    Library library(p);
    for (int i = 0; i < 3 && library.next(at, frame) == Result::Shown && at.round == 0; i++)
      shown += std::string(at.path, 1) + (library.outcome().pair ? "+" + std::string(library.outcome().paths.second, 1) : "") + " ";
    return shown;
  };
  CHECK(pairs() == "1+2 3 ");
  CHECK(Library(p).set_own("2.jpg", {PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::Fit::Whole}));
  CHECK_MSG(pairs() == "1+3 2 ", "%s", pairs().c_str());
  CHECK(Library(p).set_own("1.jpg", {PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::Fit::Crop}));
  CHECK_MSG(pairs() == "1 2 3 ", "%s", pairs().c_str());
  p.pairs = false;
  CHECK(Library(p).set_own("2.jpg", {}) && Library(p).set_own("2.jpg", {PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::Fit::Pairs}));
  CHECK(Library(p).set_own("3.jpg", {PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::kSame, PhotoOwn::Fit::Pairs}));
  CHECK_MSG(pairs() == "1 2+3 ", "%s", pairs().c_str());
}

// Two photos that people put together.
static void test_together() {
  Folder folder;
  for (int i = 1; i <= 6; i++) // the third is turned like the frame
    folder.write(std::to_string(i) + ".jpg", i == 3 ? header(300, 400, kGreen) : header(400, 300, i == 5 ? kBlue : i == 2 ? kYellow : kRed));
  folder.write("7.pfr1", {1, 2, 3});
  Library::Config c = pairs_config(folder);
  Frame frame;
  const auto round = [&] {
    std::string shown;
    PhotoPosition at;
    Library library(c);
    for (int i = 0; i < 8 && library.next(at, frame) == Result::Shown && at.round == 0; i++) {
      const PhotoPaths &paths = library.outcome().paths;
      CHECK(!std::strcmp(paths.first, at.path) && library.outcome().pair == (*paths.second != 0));
      shown += std::string(paths.first, 1) + (*paths.second ? "+" + std::string(paths.second, 1) : "") + " ";
    }
    return shown;
  };
  const auto shows = [&](const char *expected) {
    for (int i = 0; i < 2; i++) { // the second time from the copies
      const std::string shown = round();
      CHECK_MSG(shown == expected, "%s instead of %s", shown.c_str(), expected);
    }
  };
  const Library library(c);
  shows("1+2 3 4+5 6 ");
  CHECK(library.join("2.jpg", "5.jpg") == Status::Ok);
  shows("1+4 2+5 3 6 ");
  CHECK(!std::strcmp(library.own("2.jpg").with, "5.jpg") && !library.own("2.jpg").second);
  CHECK(!std::strcmp(library.own("5.jpg").with, "2.jpg") && library.own("5.jpg").second);
  Library lister(c);
  std::map<std::string, std::string> with;
  CHECK(lister.list(&with, [](void *to, const ListedPhoto &photo) { (*static_cast<std::map<std::string, std::string> *>(to))[photo.path] = photo.with; }));
  CHECK(with.size() == 7 && with["2.jpg"] == "5.jpg" && with["5.jpg"] == "2.jpg" && with["1.jpg"].empty());

  // Either of them opens the pair, always in the same order.
  for (const char *name : {"2.jpg", "5.jpg"}) {
    PhotoPosition at;
    std::strcpy(at.path, name);
    Library one(c);
    CHECK(one.load(at, frame) == Status::Ok && !std::strcmp(at.path, name) && at.partner == 0 && one.outcome().known);
    CHECK(!std::strcmp(one.outcome().paths.first, "2.jpg") && !std::strcmp(one.outcome().paths.second, "5.jpg"));
    CHECK(ink_at(frame, c, 240, 100) == kYellow && ink_at(frame, c, 240, 700) == kBlue);
    char path[PhotoPosition::kMostPath];
    PhotoLabel label;
    CHECK(one.example(at, true, 1, path, label) && !std::strcmp(path, name[0] == '2' ? "5.jpg" : "2.jpg")); // the preview needs it
  }

  // The second one may come first in the order, and the way to fill the screen does not matter.
  CHECK(library.join("5.jpg", "1.jpg") == Status::Ok && !*library.own("2.jpg").with);
  shows("2+4 3 5+1 6 ");
  PhotoOwn own = library.own("1.jpg");
  own.fit = PhotoOwn::Fit::Crop, own.dither = int(Dither::Stucki), own.strength = .5f;
  CHECK(library.set_own("1.jpg", own) && library.own("1.jpg") == own && !std::strcmp(own.with, "5.jpg"));
  shows("2+4 3 5+1 6 ");
  c.pairs = false;
  shows("2 3 4 5+1 6 ");
  c.pairs = true;

  // On a landscape frame they are as large as the screen.
  const Library::Config portrait = c;
  c = pairs_config(folder, false);
  shows("1 2 3 4 5 6 ");
  c = portrait;

  // One that cannot be used any more leaves the other one free. So does another photo with the same name.
  const std::vector<uint8_t> red = header(400, 300, kRed);
  // Cropped, the first photo is then alone.
  folder.write("5.jpg", header(400, 300, 100), 1700000100);
  CHECK(round() == "2+4 3 6 "); // it is found out now
  shows("1 2+4 3 6 ");
  folder.write("5.jpg", header(300, 400, kRed), 1700000200);
  shows("1 2+4 3 5 6 ");
  CHECK(library.erase("5.jpg") && !*library.own("1.jpg").with && library.own("1.jpg").dither == int(Dither::Stucki));
  folder.write("5.jpg", red, 1700000300);
  CHECK(!*library.own("1.jpg").with && !*library.own("5.jpg").with);
  CHECK(library.set_own("1.jpg", {}));
  shows("1+2 3 4+5 6 ");

  // Put together, then apart.
  CHECK(library.join("1.jpg", "6.jpg") == Status::Ok && library.join("6.jpg", "") == Status::Ok && folder.copies(".own").empty());
  CHECK(library.join("1.jpg", "") == Status::Ok); // it was alone
  shows("1+2 3 4+5 6 ");
  for (const char *wrong : {"1.jpg", "3.jpg", "7.pfr1", "8.jpg", "../2.jpg"})
    CHECK(library.join("1.jpg", wrong) == Status::BadArgument);
  CHECK(library.join("3.jpg", "1.jpg") == Status::BadArgument && library.join("../2.jpg", "") == Status::BadArgument);
  CHECK(folder.copies(".own").empty());

  // With only some of the photos, a pair needs both.
  folder.write("sea/a.jpg", red), folder.write("sea/b.jpg", red), folder.write("sea/c.jpg", red);
  CHECK(library.join("sea/a.jpg", "sea/c.jpg") == Status::Ok && library.join("sea/b.jpg", "1.jpg") == Status::Ok);
  c.inside = "sea";
  Library inside(c);
  std::string shown;
  for (PhotoPosition at; inside.next(at, frame) == Result::Shown && at.round == 0;)
    shown += std::string(inside.outcome().paths.first) + "+" + inside.outcome().paths.second + " ";
  CHECK_MSG(shown == "sea/a.jpg+sea/c.jpg sea/b.jpg+ ", "%s", shown.c_str());

  // Only these two: the turn never ends up on nothing.
  Folder two;
  two.write("1.jpg", red), two.write("2.jpg", red);
  c = pairs_config(two);
  Library only(c);
  CHECK(only.join("2.jpg", "1.jpg") == Status::Ok);
  PhotoPosition at;
  for (int i = 0; i < 4; i++)
    CHECK(only.next(at, frame) == Result::Shown && only.outcome().pair && !std::strcmp(at.path, "2.jpg") && at.round == uint32_t(i));

  // Many rounds at random: every photo once, and these two always together.
  c = pairs_config(folder);
  c.order = PhotoOrder::Random;
  CHECK(Library(c).join("4.jpg", "2.jpg") == Status::Ok && folder.copies(".own").size() == 6);
  Library random(c);
  PhotoPosition turn;
  std::map<uint32_t, std::multiset<std::string>> rounds;
  for (int i = 0; i < 60; i++) {
    if (random.next(turn, frame) != Result::Shown)
      break;
    const PhotoPaths &paths = random.outcome().paths;
    for (const char *path : {paths.first, paths.second})
      if (*path)
        rounds[turn.round].insert(path);
    CHECK(std::strcmp(paths.first, "2.jpg") && (std::strcmp(paths.first, "4.jpg") != 0) == (std::strcmp(paths.second, "2.jpg") != 0));
  }
  CHECK(rounds.size() > 5);
  for (const auto &[number, photos] : rounds)
    for (const std::string &photo : photos)
      CHECK_MSG(photos.count(photo) == 1, "%s twice in round %u", photo.c_str(), unsigned(number));

  // Files of the first version, without dithering and without the other photo.
  const std::string note = two.path(".photoframe/") + [] {
    char name[40];
    const uint64_t number = Library::fingerprint("1.jpg");
    std::snprintf(name, sizeof(name), "%x/%08x%08x.own", unsigned(number >> 60), unsigned(number >> 32), unsigned(number));
    return std::string(name);
  }();
  const float values[] = {3, -1, .5f};
  std::vector<uint8_t> old = {1, 2};
  old.insert(old.end(), reinterpret_cast<const uint8_t *>(values), reinterpret_cast<const uint8_t *>(values) + sizeof(values));
  FILE *file = std::fopen(note.c_str(), "wb");
  CHECK(file && std::fwrite(old.data(), 1, old.size(), file) == old.size() && std::fclose(file) == 0);
  CHECK(only.own("1.jpg") == (PhotoOwn{3, PhotoOwn::kSame, .5f, PhotoOwn::Fit::Crop}));

  Size size;
  CHECK(library.size_of("3.jpg", size) && size == Size({300, 400}) && !library.size_of("7.pfr1", size) && !library.size_of("9.jpg", size));
  Frame ready;
  Buffer<uint8_t> converted;
  CHECK(ready.create(*c.panel) == Status::Ok && pfr_encode(ready, pfr_header_for(ready, 1), converted));
  folder.write("7.pfr1", {converted.data(), converted.data() + converted.size()});
  CHECK(library.size_of("7.pfr1", size) && size == Size({480, 800}));
}

static void test_labels() {
  Folder folder;
  std::vector<uint8_t> dated = header(400, 300, kRed);
  // Another EXIF: a second table, where the date taken is.
  const std::string exif("Exif\0\0MM\0*\0\0\0\x08\0\x01\x87\x69\0\x04\0\0\0\x01\0\0\0\x1A\0\0\0\0"
                         "\0\x01\x90\x03\0\x02\0\0\0\x14\0\0\0\x2C\0\0\0\0" "2020:05:06 07:08:09", 6 + 26 + 18 + 20);
  std::vector<uint8_t> segment = {0xFF, 0xE1, 0, uint8_t(exif.size() + 2)};
  segment.insert(segment.end(), exif.begin(), exif.end());
  dated.insert(dated.begin() + 2, segment.begin(), segment.end());
  folder.write("2024/1 IMG_20230127.jpg", dated);
  folder.write("2024/2 20230128.jpg", header(400, 300, kBlue));
  folder.write("2024/3 tall.jpg", header(300, 400, kGreen));
  Library::Config c = pairs_config(folder);
  for (int i = 0; i < 2; i++) {
    PhotoPosition position;
    Frame frame;
    Library library(c);
    CHECK(library.next(position, frame) == Result::Shown && library.outcome().pair && library.outcome().known == (i == 1));
    PhotoLabels labels = library.outcome().labels;
    CHECK((labels.first.taken == Date{2020, 5, 6, 0}) && !std::strcmp(labels.first.name, "1 IMG_20230127"));
    CHECK((labels.second.taken == Date{2023, 1, 28, 0}) && !std::strcmp(labels.second.name, "2 20230128"));
    CHECK(library.load(position, frame) == Status::Ok && library.outcome().labels == labels);
    CHECK(library.next(position, frame) == Result::Shown);
    labels = library.outcome().labels;
    CHECK(labels.first.taken.year == 0 && !std::strcmp(labels.first.name, "3 tall") && labels.second.empty());
  }

  // A photo converted elsewhere knows its original name and date, and what is already written on it.
  Frame ready;
  CHECK(ready.create(*c.panel) == Status::Ok);
  PfrHeader header = pfr_header_for(ready, 0);
  header.drawn = kDateDrawn;
  PfrDetails details;
  details.add("Lake.heic", {2024, 7, 9, 0});
  details.add("Hill.jpg", {});
  Buffer<uint8_t> file;
  CHECK(pfr_encode(ready, header, file, details));
  Folder other;
  other.write("20200101.pfr1", {file.data(), file.data() + file.size()});
  Library library(config(other));
  PhotoPosition position;
  CHECK(library.next(position, ready) == Library::Result::Shown);
  const PhotoLabels &labels = library.outcome().labels;
  CHECK((labels.first.taken == Date{2024, 7, 9, 0}) && !std::strcmp(labels.first.name, "Lake") && labels.first.drawn == kDateDrawn);
  CHECK(labels.second.taken.year == 0 && !std::strcmp(labels.second.name, "Hill") && labels.second.drawn == kDateDrawn);
}

// PNG files, also when the name says something else, alone and in a pair.
static void test_png_files() {
  Folder folder;
  const std::vector<uint8_t> png = read_file(TEST_DATA "/png/rgba-8.png"), interlaced = read_file(TEST_DATA "/png/interlaced.png");
  folder.write("1.PNG", png);
  folder.write("2.jpg", png);
  folder.write("3.png", interlaced);
  folder.write("4.jpg", photo());
  Library::Config c = pairs_config(folder);
  c.convert = convert;
  PhotoPosition position;
  Frame frame;
  Library library(c);
  CHECK(library.next(position, frame) == Result::Shown && !std::strcmp(position.path, "1.PNG") && library.outcome().pair);
  CHECK(position.partner == Library::fingerprint("2.jpg"));
  CHECK(library.next(position, frame) == Result::Shown && !std::strcmp(position.path, "4.jpg") && !library.outcome().pair);
  // The one that cannot be opened is known as such, until a version of the frame that can open more photos.
  const std::vector<std::string> bad = folder.copies(".bad");
  CHECK(bad.size() == 1);
  g_converted = 0;
  position = {};
  strcpy(position.path, "2.jpg");
  CHECK(library.next(position, frame) == Result::Shown && g_converted == 0);
  std::vector<uint8_t> note = read_file(bad[0]);
  note.pop_back();
  folder.write(bad[0].substr(folder.root.size() + 1), note);
  strcpy(position.path, "2.jpg");
  CHECK(library.next(position, frame) == Result::Shown && g_converted == 1);
}

static void test_ready_files() {
  Folder folder;
  const Panel &panel = *find_panel("GDEP073E01");
  Frame frame;
  Buffer<uint8_t> file;
  CHECK(frame.create(panel) == Status::Ok);
  frame.fill(kRed);
  CHECK(pfr_encode(frame, pfr_header_for(frame, 1), file));
  folder.write("ready.pfr1", {file.data(), file.data() + file.size()});
  CHECK(frame.create(*find_panel("GDEB0709E01")) == Status::Ok);
  CHECK(pfr_encode(frame, pfr_header_for(frame, 1), file));
  folder.write("other panel.pfr1", {file.data(), file.data() + file.size()});
  folder.write("old.PFR1", read_file(TEST_DATA "/default-v1.pfr1"));
  folder.write("photo.jpg", photo());

  Library::Config c = config(folder);
  c.convert = nullptr; // a board that does not convert photos
  PhotoPosition position;
  std::map<std::string, int> shown;
  for (int i = 0; i < 6; i++) {
    CHECK(Library(c).next(position, frame) == Result::Shown);
    CHECK(frame.width() == panel.width && frame.height() == panel.height);
    shown[position.path]++;
  }
  CHECK(shown.size() == 2 && shown["ready.pfr1"] == 3 && shown["old.PFR1"] == 3);
  CHECK(folder.copies(".pfr1").empty() && folder.copies(".bad").size() == 1);
  unlink(folder.path("ready.pfr1").c_str());
  unlink(folder.path("old.PFR1").c_str());
  unlink(folder.path("other panel.pfr1").c_str());
  CHECK(Library(c).next(position, frame) == Result::NoneReadable);
}

// Only the photos in one of the folders.
static void test_inside() {
  Folder folder;
  for (const char *name : {"a.jpg", "sea/b.jpg", "sea/2026/c.jpg", "seaside/d.jpg"})
    folder.write(name, photo());
  PhotoPosition position;
  Frame frame;
  Library::Config c = config(folder);
  for (int i = 0; i < 4; i++)
    CHECK(Library(c).next(position, frame) == Result::Shown);
  c.inside = "sea";
  g_converted = 0;
  std::set<std::string> shown;
  for (int i = 0; i < 40; i++) {
    Library library(c);
    CHECK(library.next(position, frame) == Result::Shown && library.photos() == 2);
    shown.insert(position.path);
  }
  CHECK((shown == std::set<std::string>{"sea/b.jpg", "sea/2026/c.jpg"}));
  CHECK(g_converted == 0 && folder.copies(".pfr1").size() == 4); // the copies of the other photos are still there
  c.inside = "deleted";
  CHECK(Library(c).next(position, frame) == Result::NoPhotos);
  c.folder = "/tmp/photoframe-test-missing";
  CHECK(Library(c).next(position, frame) == Result::Failed);
}

// To see on the phone what the settings do.
static void test_examples() {
  Folder folder;
  folder.write("1 wide.jpg", header(400, 300, kRed));
  folder.write("2 tall.jpg", header(300, 400, kBlack));
  folder.write("3 ready.pfr1", {1, 2, 3});
  folder.write("4 damaged.jpg", {1, 2, 3});
  folder.write("5 wide because turned.jpg", header(300, 400, kBlue, 6));
  folder.write("6 tall.jpg", header(300, 400, kBlack));
  const auto examples = [](const Library::Config &c, const char *current, bool only_turned) {
    PhotoPosition position;
    std::strcpy(position.path, current);
    std::string found;
    char path[PhotoPosition::kMostPath];
    PhotoLabel label;
    for (int n = 0; n < 9 && Library(c).example(position, only_turned, n, path, label); n++) {
      found += path[0];
      CHECK(!std::strncmp(path, label.name, std::strlen(label.name)) && label.name[0]);
    }
    return found;
  };
  Library::Config c = pairs_config(folder);
  CHECK(examples(c, "", false) == "1256" && examples(c, "", true) == "15");
  CHECK(examples(c, "2 tall.jpg", false) == "2561" && examples(c, "2 tall.jpg", true) == "51");
  CHECK(examples(c, "3 ready.pfr1", false) == "5612"); // the current one is not an original
  CHECK(examples(pairs_config(folder, false), "6 tall.jpg", true) == "62");
  c.order = PhotoOrder::Random;
  std::string any = examples(c, "5 wide because turned.jpg", false);
  CHECK(any[0] == '5');
  std::sort(any.begin(), any.end());
  CHECK(any == "1256");
  c.limits.pixels = 300 * 400 - 1;
  CHECK(examples(c, "", false).empty());
  c.convert = nullptr;
  CHECK(examples(c, "", false).empty());
  CHECK(folder.copies("").empty());

  // Many ready files do not hide the others.
  Folder large;
  for (int i = 0; i < 60; i++)
    large.write("a" + std::to_string(i) + ".pfr1", {1});
  large.write("z.jpg", header(400, 300, kRed));
  CHECK(examples(pairs_config(large), "a5.pfr1", false) == "z");
}

static void test_folders() {
  Folder folder;
  for (const char *name : {"a.jpg", "sea/2026/c.JPG", "sea 10/d.png", "sea 9/e.pfr1", "texts/notes.txt", ".hidden/f.jpg", "deep/er/and/deeper/g.jpg"})
    folder.write(name, {1});
  FolderName names[10];
  std::string found;
  const auto list = [&](int most) {
    const int count = list_folders(folder.root.c_str(), names, most);
    found.clear();
    for (int i = 0; i < count; i++)
      found += std::string(names[i].path) + ";";
    return found;
  };
  CHECK_MSG(list(10) == "deep;deep/er;deep/er/and;deep/er/and/deeper;sea;sea 9;sea 10;sea/2026;", "%s", found.c_str());
  CHECK(list(3) == "deep;deep/er;deep/er/and;" && list(0).empty());
  CHECK(list_folders("/tmp/photoframe-test-missing", names, 10) == 0);
  folder.write(std::string(200, 'n') + "/h.jpg", {1}); // its name cannot be written in the settings
  CHECK(list_folders(folder.root.c_str(), names, 10) == 8);
}

static void test_long_paths() {
  Folder folder;
  std::string deep;
  for (int i = 0; i < 6; i++)
    deep += std::string(100, char('a' + i)) + "/";
  folder.write(deep + "too far.jpg", photo());
  folder.write(deep.substr(0, 303) + std::string(200, 'x') + ".jpg", photo());
  PhotoPosition position;
  Frame frame;
  CHECK(Library(config(folder)).next(position, frame) == Result::Shown);
  CHECK(std::strlen(position.path) == 507);
  CHECK(Library(config(folder)).next(position, frame) == Result::Shown && std::strlen(position.path) == 507);
  CHECK(Library(config(folder)).load(position, frame) == Status::Ok);
  std::strcpy(position.path, "missing.jpg");
  CHECK(Library(config(folder)).load(position, frame) == Status::ReadFailed);
}

// The same bytes, whatever way they are read.
static void test_reader() {
  Folder folder;
  std::vector<uint8_t> data(100000);
  uint32_t seed = 1;
  const auto next = [&seed](size_t limit) {
    seed = seed * 1664525u + 1013904223u;
    return size_t((uint64_t(seed) * limit) >> 32);
  };
  for (uint8_t &value : data)
    value = uint8_t(next(256));
  folder.write("data", data);
  FileReader file;
  MemoryReader memory(data.data(), data.size());
  CHECK(file.open(folder.path("data").c_str()) == Status::Ok && file.size() == data.size() && file.modified() == 1700000000);
  std::vector<uint8_t> a(40000), b(40000);
  for (int i = 0; i < 3000; i++) {
    if (next(3) == 0) {
      const size_t to = next(data.size() + 1);
      CHECK(file.seek(to) && memory.seek(to));
    }
    const size_t count = next(next(4) ? 3000 : a.size()), got = file.read(a.data(), count);
    CHECK(got == memory.read(b.data(), count) && std::equal(a.begin(), a.begin() + long(got), b.begin()));
  }
  CHECK(!file.seek(data.size() + 1) && !memory.seek(data.size() + 1) && !file.failed());
  CHECK(file.open(folder.path("missing").c_str()) == Status::ReadFailed && file.open(folder.root.c_str()) == Status::ReadFailed);
  CHECK(file.read(a.data(), 10) == 0);
}

int main() {
  test_reader();
  test_empty();
  test_rounds();
  test_names();
  test_copies();
  test_in_advance();
  test_pairs();
  test_real_pair();
  test_damaged_pairs();
  test_limits();
  test_pair_rounds();
  test_unused_copies();
  test_unreadable();
  test_managing();
  test_together();
  test_labels();
  test_png_files();
  test_ready_files();
  test_inside();
  test_examples();
  test_folders();
  test_long_paths();
  return test_result();
}
