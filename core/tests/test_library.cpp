// The photos of a folder, on the disk of the computer.
#include "photoframe/library.h"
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
  return render_progressive(file, panel, options, frame);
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
  test_unused_copies();
  test_unreadable();
  test_ready_files();
  test_inside();
  test_long_paths();
  return test_result();
}
