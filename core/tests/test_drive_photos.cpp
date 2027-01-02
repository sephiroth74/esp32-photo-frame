// The photos of a Google Drive that does not exist: its answers are made up, in the form of the real ones.
#include "photoframe/drive_photos.h"
#include "photoframe/exif.h"
#include "photoframe/png.h"
#include "photoframe/progressive.h"
#include "test_folder.h"
#include <algorithm>
#include <map>
#include <set>

using namespace pf;
using Names = std::set<std::string>;

static const Panel &panel = *find_panel("GDEP073E01");

struct File {
  std::string name, folder = "top", kind = "image/jpeg", modified = "2026-01-01T10:00:00.000Z", taken = "";
  int width = 4000, height = 3000;
  size_t bytes = 3000000;
  bool thumbnail = true;
};

static std::string decoded(const std::string &from) {
  std::string to;
  for (size_t i = 0; i < from.size(); i++)
    if (from[i] == '%')
      to += char(std::stoi(from.substr(i + 1, 2), nullptr, 16)), i += 2;
    else
      to += from[i];
  return to;
}
static std::string value(const std::string &address, const std::string &name) {
  const size_t at = address.find(name + "=");
  return at == std::string::npos ? "" : decoded(address.substr(at + name.size() + 1, address.find('&', at) - at - name.size() - 1));
}

// The Drive, and the board that talks to it.
struct Google final : DriveHost {
  Folder disk;
  std::map<std::string, File> files;
  std::map<std::string, std::string> folders; // id: id of the one it is in
  std::vector<std::string> asked;
  size_t page = 300, free = 100000000;
  int answers = -1, steps = -1; // then it does not answer, or something more urgent comes
  DriveAnswer failure = DriveAnswer::Unreachable;
  bool is_open = false, links_work = true;
  std::string link_start = "https://lh3.googleusercontent.com/drive-storage/";

  std::string root() const { return disk.root + "/drive"; }
  Google() { mkdir(root().c_str(), 0777); }

  const char *open() override {
    static std::string path;
    CHECK(!is_open);
    is_open = true;
    return (path = root()).c_str();
  }
  void close() override { is_open = false; }
  size_t room() override { return free; }
  bool go_on() override { return steps < 0 || steps-- > 0; }

  static DriveAnswer say(const std::string &text, Buffer<uint8_t> &data, size_t &length) {
    CHECK(data.resize(text.size() + 1));
    std::memcpy(data.data(), text.data(), text.size());
    length = text.size();
    return DriveAnswer::Ok;
  }
  std::string list(const std::string &folder, const std::string &token) const {
    std::vector<std::string> all;
    for (const auto &[id, above] : folders)
      if (above == folder)
        all.push_back("{\"id\":\"" + id + "\",\"name\":\"" + id + "\",\"mimeType\":\"application/vnd.google-apps.folder\"}");
    for (const auto &[id, file] : files)
      if (file.folder == folder)
        all.push_back("{\"id\":\"" + id + "\",\"name\":\"" + file.name + "\",\"mimeType\":\"" + file.kind + "\",\"modifiedTime\":\"" + file.modified +
                      "\",\"size\":\"" + std::to_string(file.bytes) + "\"" +
                      (file.width ? ",\"imageMediaMetadata\":{\"width\":" + std::to_string(file.width) + ",\"height\":" + std::to_string(file.height) +
                                        (file.taken.empty() ? "" : ",\"time\":\"" + file.taken + "\"") + "}"
                                  : "") +
                      "}");
    const size_t from = token.empty() ? 0 : std::stoul(token.substr(5)), to = std::min(all.size(), from + page);
    std::string text = to < all.size() ? "{\"nextPageToken\":\"from " + std::to_string(to) + "\",\"files\":[" : "{\"files\":[";
    for (size_t i = from; i < to; i++)
      text += (i > from ? "," : "") + all[i];
    return text + "]}";
  }
  DriveAnswer get(const char *address, bool with_permission, size_t most, Buffer<uint8_t> &data, size_t &length) override {
    CHECK(!is_open); // the phone could not see the photos meanwhile
    const std::string url = address, api = "https://www.googleapis.com/drive/v3/files";
    asked.push_back(url);
    if (answers == 0)
      return failure;
    answers -= answers > 0;
    CHECK_MSG(with_permission == (url.rfind(api, 0) == 0), "%s", address);
    if (!with_permission) {
      const std::string id = url.substr(link_start.size(), url.find('=') - link_start.size());
      if (!links_work || !files.count(id))
        return DriveAnswer::Refused;
      const std::vector<uint8_t> photo = read_file(TEST_DATA "/jpeg/half-color.jpg");
      CHECK(most > photo.size());
      return say(std::string(photo.begin(), photo.end()), data, length);
    }
    if (url[api.size()] == '?') {
      const std::string q = value(url, "q"), folder = q.substr(1, q.find('\'', 1) - 1);
      if (folder != "top" && !folders.count(folder))
        return DriveAnswer::Missing;
      return say(list(folder, value(url, "pageToken")), data, length);
    }
    const std::string id = url.substr(api.size() + 1, url.find('?') - api.size() - 1);
    if (!files.count(id))
      return DriveAnswer::Missing;
    const File &file = files[id];
    if (value(url, "alt") == "media") {
      CHECK(most == file.bytes);
      return say("original of " + id, data, length);
    }
    return say(file.thumbnail ? "{\"thumbnailLink\":\"" + link_start + id + "=s220\"}" : "{}", data, length);
  }

  // What was downloaded.
  Names there(const std::string &ending = "") const {
    std::vector<std::string> all;
    walk(root(), all);
    Names names;
    for (const std::string &path : all) {
      const std::string name = path.substr(root().size() + 1);
      struct stat info;
      if (name[0] != '.' && stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
          (ending.empty() || (name.size() > ending.size() && name.substr(name.size() - ending.size()) == ending)))
        names.insert(name);
    }
    return names;
  }
  size_t count(const std::string &part) const {
    return size_t(std::count_if(asked.begin(), asked.end(), [&](const std::string &url) { return url.find(part) != std::string::npos; }));
  }
};

static DrivePhotos::Config config(const char *folder = "top") {
  DrivePhotos::Config c;
  c.folder = folder;
  c.panel = &panel;
  c.order = PhotoOrder::Name;
  c.limits = {20000000, 52000000};
  return c;
}

static std::string joined(const Names &names) {
  std::string all;
  for (const std::string &name : names)
    all += name + " ";
  return all;
}

static void read_all(DriveList &list, const Google &google) {
  Buffer<char> address;
  CHECK(list.start("top"));
  while (list.more()) {
    CHECK(list.ask(address));
    const std::string url = address.data(), q = value(url, "q"), folder = q.substr(1, q.find('\'', 1) - 1);
    const std::string answer = google.list(folder, value(url, "pageToken"));
    CHECK(list.read(answer.data(), answer.size()));
  }
  CHECK(list.finish(1234567890123));
}

static void test_list() {
  Google google;
  google.page = 2;
  google.folders = {{"Sea", "top"}, {"Far", "Sea"}, {"Empty", "top"}};
  google.files = {{"1", {"b.JPG"}},
                  {"2", {"IMG_1.HEIC", "Sea", "image/heif"}},
                  {"3", {"img_1.jpg", "Sea"}},
                  {"4", {"IMG_1.png", "Sea", "image/png"}},
                  {"5", {"..a/b:c?.jpeg", "Far"}},
                  {"6", {"ready.PFR1", "Far", "application/octet-stream"}},
                  {"7", {"film.mp4", "top", "video/mp4"}},
                  {"8", {"notes.pdf", "top", "application/pdf"}},
                  {"9", {"drawing.svg", "top", "image/svg+xml"}},
                  {"a'b", {"strange.jpg"}},
                  {"10", {"no extension", "top"}}};
  google.files["5"].taken = "2019:08:14 12:30:11";
  DriveList list;
  read_all(list, google);
  Names names;
  for (size_t i = 0; i < list.count(); i++)
    names.insert(list[i].path);
  CHECK_MSG(names == (Names{"b.jpg", "no extension.jpg", "Sea/IMG_1.jpg", "Sea/img_1 2.jpg", "Sea/IMG_1 3.jpg", "Sea/Far/a-b-c-.jpg", "Sea/Far/ready.pfr1"}),
            "%s", joined(names).c_str());
  CHECK(list.summary().photos == 7 && list.summary().checked == 1234567890123 && !std::strcmp(list.summary().folder, "top"));
  const int dated = list.find("Sea/Far/a-b-c-.jpg");
  CHECK(dated >= 0 && list[dated].taken == (Date{2019, 8, 14, 0}) && list[dated].size == (Size{4000, 3000}) && list[dated].bytes == 3000000);
  CHECK(!std::strcmp(list[dated].id, "5") && list[dated].kind == DrivePhoto::Kind::Readable);
  CHECK(list[list.find("Sea/IMG_1.jpg")].kind == DrivePhoto::Kind::Other && list[list.find("Sea/Far/ready.pfr1")].kind == DrivePhoto::Kind::Prepared);
  CHECK(list.find("Sea/IMG_2.jpg") < 0);
  for (size_t i = 0; i < list.count(); i++)
    CHECK_MSG(Library::valid(list[i].path), "%s", list[i].path);

  // Its file.
  const std::string path = google.disk.path("list"), temporary = google.disk.path("temporary");
  CHECK(list.save(temporary.c_str(), path.c_str()));
  DriveList again;
  CHECK(again.load(path.c_str()) && again.count() == 7 && !std::strcmp(again[3].path, list[3].path) && again.same(3, list, 3) && !again.same(3, list, 4));
  DriveList::Summary summary;
  CHECK(DriveList::peek(path.c_str(), summary) && summary.photos == 7 && !std::strcmp(summary.folder, "top"));
  std::vector<uint8_t> data = read_file(path);
  data[data.size() / 2] ^= 1;
  google.disk.write("list", data);
  CHECK(!again.load(path.c_str()) && again.count() == 7);
  data.resize(50);
  google.disk.write("list", data);
  CHECK(!again.load(path.c_str()) && !DriveList::peek(path.c_str(), summary) && !again.load("/nowhere"));

  // Without a converter only .pfr1 files are of use.
  Buffer<char> address;
  CHECK(list.start("top", false));
  const std::string answer = "{\"files\":[{\"id\":\"1\",\"name\":\"a.jpg\",\"mimeType\":\"image/jpeg\"},{\"id\":\"2\",\"name\":\"a.pfr1\",\"mimeType\":\"text/plain\"}]}";
  CHECK(list.read(answer.data(), answer.size()) && list.finish(1) && list.count() == 1 && !std::strcmp(list[0].path, "a.pfr1"));
  CHECK(!list.start("a b") && list.start("top") && !list.read("{", 1) && !list.read("{}", 2) && !list.finish(1));
}

// The frame must find the photos in the order in which they were downloaded.
static Status convert(Reader &file, const Panel &to, const RenderOptions &options, Frame &frame) {
  return render_progressive(file, to, options, frame);
}

static void test_order() {
  for (const PhotoOrder order : {PhotoOrder::Random, PhotoOrder::Name}) {
    Google google;
    DriveList list;
    for (int i = 0; i < 40; i++)
      google.files["id" + std::to_string(i)] = {"photo " + std::to_string(i) + ".jpg"};
    read_all(list, google);
    const std::vector<uint8_t> photo = read_file(TEST_DATA "/jpeg/half-color.jpg");
    for (size_t i = 0; i < list.count(); i++)
      google.disk.write(list[i].path, photo);
    Library::Config c;
    c.folder = google.disk.root.c_str();
    c.panel = &panel;
    c.options = suggested_options(panel);
    c.order = order;
    c.convert = [](Reader &, const Panel &, const RenderOptions &, Frame &) { return Status::Ok; };
    c.keep_copies = false;
    Library library(c);
    PhotoPosition position;
    position.round = 77;
    Frame frame;
    for (int i = 0; i < 33; i++)
      CHECK(library.next(position, frame) == Library::Result::Shown);
    uint16_t which[16];
    CHECK(list.next_ones(position, order, which, 16) == 16);
    Names ready;
    for (const uint16_t one : which)
      ready.insert(list[one].path);
    int unexpected = 0;
    for (int i = 0; i < 16; i++) {
      CHECK(library.next(position, frame) == Library::Result::Shown);
      unexpected += !ready.count(position.path);
    }
    CHECK_MSG(unexpected <= 1, "%d", unexpected); // a new round does not start from the photo that ended the one before
    CHECK(list.next_ones({}, order, which, 0) == 0);
    Names all;
    PhotoPosition start;
    uint16_t every[60];
    CHECK(list.next_ones(start, order, every, 60) == 40);
    for (int i = 0; i < 40; i++)
      all.insert(list[every[i]].path);
    CHECK(all.size() == 40);
  }
}

static void test_download() {
  Google google;
  google.folders = {{"Sea", "top"}};
  for (int i = 1; i <= 9; i++)
    google.files[std::to_string(i)] = {std::to_string(i) + ".jpg"};
  google.files["3"].taken = "2019:08:14 12:30:11";
  google.files["4"] = {"4.heic", "top", "image/heif"};
  google.files["5"] = {"5.pfr1", "top", "application/octet-stream", "", "", 0, 0, 384025};
  google.files["6"].thumbnail = false;                  // Google has not made it yet
  google.files["7"] = {"7.tif", "top", "image/tiff"};   // nor can it
  google.files["7"].thumbnail = false;
  google.files["8"].thumbnail = false, google.files["8"].bytes = 30000000; // too large for the board
  google.files["a"] = {"a.jpg", "Sea"};
  DrivePhotos::Turn turn;
  DrivePhotos photos(google, config());
  DrivePhotos::Stock stock;
  CHECK(photos.look(turn, 5, stock) && !stock.listed && stock.missing == 0);

  DrivePhotos::Outcome outcome = photos.fetch(turn, 1, false, 1000);
  CHECK(outcome.answer == DriveAnswer::Ok && outcome.complete && outcome.downloaded == 1);
  CHECK_MSG(google.there() == Names{"1.jpg"}, "%s", joined(google.there()).c_str());
  CHECK(google.asked.size() == 4 && google.asked.back() == "https://lh3.googleusercontent.com/drive-storage/1=s1067-rj");
  CHECK(read_file(google.root() + "/1.jpg") == read_file(TEST_DATA "/jpeg/half-color.jpg"));
  CHECK(photos.look(turn, 5, stock) && stock.listed && stock.missing == 4 && stock.list.photos == 10 && stock.list.checked == 1000 && stock.ready == -1);
  CHECK(photos.look(turn, 0, stock, true) && stock.missing == 0 && stock.ready == 1);

  google.asked.clear();
  std::strcpy(turn.position.path, "1.jpg");
  outcome = photos.fetch(turn, 8, false, 2000);
  CHECK(outcome.answer == DriveAnswer::Ok && outcome.complete && outcome.downloaded == 6);
  CHECK_MSG(google.there() == (Names{"1.jpg", "2.jpg", "3.jpg", "4.jpg", "5.pfr1", "6.jpg", "9.jpg"}), "%s", joined(google.there()).c_str());
  CHECK(google.count(" in%20parents") == 0 && google.count("alt=media") == 2); // 5 and 6
  CHECK(google.asked.back().find("lh3") != std::string::npos);                 // all the pictures are at the end
  // The date that Google knows is written in the photo.
  FileReader file;
  PhotoInfo info;
  CHECK(file.open((google.root() + "/3.jpg").c_str()) == Status::Ok && read_info(file, info) && info.taken == (Date{2019, 8, 14, 0}) && info.orientation == 1);
  Frame frame;
  CHECK(file.seek(0) && frame.create(panel) == Status::Ok && convert(file, panel, suggested_options(panel), frame) == Status::Ok);

  // 7 and 8 cannot be had: nobody asks for them again, until there is a new list.
  google.asked.clear();
  CHECK(photos.look(turn, 8, stock) && stock.missing == 0);
  DrivePhotos later(google, config());
  CHECK(later.look(turn, 8, stock) && stock.missing == 0);
  CHECK(later.fetch(turn, 8, false, 3000).complete && google.asked.empty());
  CHECK(later.fetch(turn, 8, true, 3000).complete && google.count("fields=thumbnailLink") == 2);
  CHECK(later.look(turn, 9, stock) && stock.list.checked == 3000 && stock.missing == 1); // Sea/a.jpg

  // Library sees them as any other.
  Library::Config c;
  const std::string root = google.root();
  c.folder = root.c_str();
  c.panel = &panel;
  c.options = suggested_options(panel);
  c.order = PhotoOrder::Name;
  c.convert = convert;
  Library library(c);
  PhotoPosition position;
  CHECK(library.next(position, frame) == Library::Result::Shown && !std::strcmp(position.path, "1.jpg") && library.photos() == 7);
}

static void test_changes() {
  Google google;
  google.folders = {{"Sea", "top"}, {"other", "nowhere"}};
  for (int i = 1; i <= 4; i++)
    google.files[std::to_string(i)] = {std::to_string(i) + ".jpg", i == 4 ? "Sea" : "top"};
  google.files["9"] = {"2.jpg", "other"};
  DrivePhotos::Turn turn;
  CHECK(DrivePhotos(google, config()).fetch(turn, 8, false, 1).downloaded == 4);
  google.disk.write("drive/stranger.jpg", {1, 2, 3});

  google.files["2"].modified = "2026-02-02T10:00:00.000Z";
  google.files.erase("3");
  google.files["5"] = {"5.jpg"};
  google.asked.clear();
  DrivePhotos photos(google, config());
  CHECK(photos.fetch(turn, 1, true, 2).complete);
  CHECK_MSG(google.there() == (Names{"1.jpg", "Sea/4.jpg"}), "%s", joined(google.there()).c_str());
  CHECK(photos.fetch(turn, 8, false, 2).downloaded == 2 && google.there().size() == 4);

  // Another folder: the photos of the one before go away, also those with the same name.
  DrivePhotos::Stock stock;
  DrivePhotos another(google, config("other"));
  CHECK(another.look(turn, 8, stock) && !stock.listed && google.there().size() == 4);
  CHECK(another.fetch(turn, 0, false, 3).complete && google.there().empty());
  struct stat info;
  CHECK(stat((google.root() + "/Sea").c_str(), &info) != 0); // nor is there an empty folder
  CHECK(another.fetch(turn, 8, false, 3).downloaded == 1 && google.there() == Names{"2.jpg"});

  // Nothing chosen, or a folder that is no longer there.
  CHECK(DrivePhotos(google, config("")).fetch(turn, 8, false, 4).answer == DriveAnswer::Missing);
  CHECK(DrivePhotos(google, config("gone")).fetch(turn, 8, false, 4).answer == DriveAnswer::Missing && google.there().size() == 1);

  CHECK(erase_folder(google.root().c_str()) && stat(google.root().c_str(), &info) != 0 && erase_folder(google.root().c_str()));
}

static void test_failures() {
  Google google;
  google.page = 3;
  for (int i = 1; i <= 8; i++)
    google.files[std::to_string(i)] = {std::to_string(i) + ".jpg"};
  DrivePhotos::Turn turn;
  const auto fetch = [&](int ahead, bool again = false) { return DrivePhotos(google, config()).fetch(turn, ahead, again, 5); };
  // The connection ends after every possible number of answers: what there was stays, and the next time it goes on from there.
  for (int answers = 0; answers < 3; answers++) { // the list takes three
    google.answers = answers;
    const DrivePhotos::Outcome outcome = fetch(2);
    CHECK(outcome.answer == DriveAnswer::Unreachable && !outcome.complete && google.there().empty());
  }
  for (int answers = 3; answers < 7; answers++) { // two links, two photos
    google.answers = answers;
    const DrivePhotos::Outcome outcome = fetch(2);
    CHECK_MSG(outcome.answer == DriveAnswer::Unreachable && !outcome.complete && google.there().size() == (answers == 6 ? 1u : 0u), "%d", answers);
    CHECK(answers == 6 || erase_folder(google.root().c_str()));
    mkdir(google.root().c_str(), 0777);
  }
  google.answers = 2;
  CHECK(fetch(2).complete && google.there().size() == 2); // only the one that was missing
  google.answers = 1;
  CHECK(fetch(2, true).answer == DriveAnswer::Unreachable && google.there().size() == 2);
  google.answers = 0, google.failure = DriveAnswer::SignIn;
  CHECK(fetch(4).answer == DriveAnswer::SignIn && fetch(2).complete);
  google.answers = -1;

  // Something more urgent.
  google.steps = 3;
  const DrivePhotos::Outcome outcome = fetch(6);
  CHECK(outcome.answer == DriveAnswer::Ok && !outcome.complete && outcome.downloaded == 0);
  google.steps = -1;

  // Google does not make small copies any more, or gives an address that is not its own: the originals are still there.
  google.links_work = false;
  CHECK(fetch(3).complete && google.there().size() == 3 && google.count("3?alt=media") == 1);
  for (const char *start : {"https://lh3.googleusercontent.com.evil.example/", "http://lh3.googleusercontent.com/", "https://evil.example/.googleusercontent.com/",
                            "https://user@evil.example?.googleusercontent.com/"}) {
    google.link_start = start;
    google.asked.clear();
    google.disk.write("drive/4.jpg", {});
    std::remove((google.root() + "/4.jpg").c_str());
    CHECK_MSG(fetch(4).complete && google.count("evil") == 0 && google.count("http://") == 0 && google.count("4?alt=media") == 1, "%s", start);
  }
}

// Google turns what is transparent into black. A large PNG, instead, is a photo.
static void test_drawings() {
  Google google;
  google.files = {{"small", {"small.png", "top", "image/png"}}, {"large", {"large.png", "top", "image/png"}}, {"photo", {"photo.jpg"}}};
  google.files["small"].bytes = google.files["photo"].bytes = 400000;
  DrivePhotos::Turn turn;
  CHECK(DrivePhotos(google, config()).fetch(turn, 3, false, 1).downloaded == 3);
  CHECK(google.count("alt=media") == 1 && google.count("small?alt=media") == 1 && google.count("fields=thumbnailLink") == 2);
}

static void test_room() {
  Google google;
  for (int i = 1; i <= 9; i++)
    google.files[std::to_string(i)] = {std::to_string(i) + ".jpg"};
  const size_t one = read_file(TEST_DATA "/jpeg/half-color.jpg").size();
  google.free = 4 * one + one / 2;
  DrivePhotos::Turn turn;
  DrivePhotos::Config c = config();
  c.usual = one;
  const auto fetch = [&](int ahead) { return DrivePhotos(google, c).fetch(turn, ahead, false, 5); };
  CHECK(fetch(8).complete && google.there() == (Names{"1.jpg", "2.jpg", "3.jpg", "4.jpg"}));
  CHECK(google.count("fields=thumbnailLink") == 4); // the others are not even asked for
  // Those already seen make room, but never the ones on the display.
  google.free = one / 2;
  std::strcpy(turn.position.path, "3.jpg");
  std::strcpy(turn.shown.first, "3.jpg");
  std::strcpy(turn.shown.second, "2.jpg");
  CHECK(fetch(8).downloaded == 1);
  CHECK_MSG(google.there() == (Names{"2.jpg", "3.jpg", "4.jpg", "5.jpg"}), "%s", joined(google.there()).c_str());
  google.free = 0;
  google.asked.clear();
  CHECK(fetch(8).complete && google.there().size() == 4 && google.asked.empty());
  // They can also be larger than expected.
  c.usual = 1;
  std::strcpy(turn.position.path, "5.jpg");
  const DrivePhotos::Outcome outcome = fetch(2);
  CHECK(outcome.answer == DriveAnswer::Ok && outcome.downloaded == 2);
  CHECK_MSG(google.there() == (Names{"2.jpg", "3.jpg", "6.jpg", "7.jpg"}), "%s", joined(google.there()).c_str());
}

static void test_many() {
  Google google;
  google.page = 300;
  for (int i = 0; i < 5400; i++)
    google.files["id" + std::to_string(i)] = {"A photo with a fairly long name " + std::to_string(i) + ".jpg"};
  memory_reset_peak();
  const size_t before = memory_in_use();
  {
    DriveList list;
    read_all(list, google);
    CHECK(list.count() == DriveList::kMostPhotos);
    uint16_t which[10];
    CHECK(list.next_ones({}, PhotoOrder::Random, which, 10) == 10);
    std::printf("  %u photos take %u KB, at most %u KB\n", unsigned(list.count()), unsigned((memory_in_use() - before) / 1024), unsigned((memory_peak() - before) / 1024));
  }
  CHECK(memory_in_use() == before && memory_peak() - before < 3 * 1024 * 1024);
}

int main() {
  test_list();
  test_order();
  test_download();
  test_changes();
  test_failures();
  test_drawings();
  test_room();
  test_many();
  return test_result();
}
