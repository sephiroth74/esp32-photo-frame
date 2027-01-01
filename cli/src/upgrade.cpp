// Updates .pfr1 files made by older versions of this tool and of the app, without changing a single dot of the image.
#include "files.h"
#include "photoframe/small.h"
#include <cmath>
#include <iostream>
#include <regex>

namespace fs = std::filesystem;
using namespace pf;

namespace {

// The digits of the date that the old tool could draw at the bottom right, white on a darker box: Arial, 20 pixels.
// # is always white, . is the photo behind, + is the border between them.
constexpr int kRows = 15, kSlash = 10;
constexpr const char *kArial[kRows] = {
    "..++###++.. .....+#+... ..++###++.. ..++###++.. ......+#+.. ..+######+. ...++##++.. +#########+ ..++###++.. ..++###+... ...+#+",
    "..+#+++#+.. ....++#+... .+##+++##+. .+##+++#+.. .....+##+.. ..+#++++++. ..+##++##+. ++++++++##+ .++#+++##+. .+##+++#+.. ...+#+",
    ".+#+..++#+. ...++##+... .+#+...+#+. .+#+...+#+. ....+###+.. ..#+....... .+#++..+#+. .......+#+. .+#+...+#+. .+#+...+#+. ...+#.",
    ".+#+...+#+. ..+##+#+... .##+....##. .+#....+#+. ....+#+#+.. .+#+....... .+#+....++. ......+#+.. .+#+...+#+. +##+...+##. ...#+.",
    ".##.....##. ..##++#+... +++.....##+ .......+#+. ...+#++#+.. .+#+....... .#+........ .....+##+.. .+#+...+#+. +#+.....+#+ ..+#+.",
    "+#+.....+#+ ..++.+#+... .......+##. ....+++#++. ..++#++#+.. .+#++##++.. +#+++##++.. .....+#+... .+##+++##+. +#+.....##+ ..+#+.",
    "+#+.....+#+ .....+#+... ......++#+. ....+###+.. ..+#+.+#+.. .+##++###+. +#+##+###+. ....+##+... ..+#####+.. +##+...+##+ ..++..",
    "+#+.....+#+ .....+#+... ......+#+.. ....+++##+. .+#+..+#+.. .+#+...+##. +##++..+#+. ....+#+.... .++#+++##+. .+##+++###+ ..#+..",
    "+#+.....+#+ .....+#+... ....++#++.. .......+##+ .+#+..+#+.. ........##+ +##+...+##+ ....+#+.... .+#+...+#+. .++####++#+ .+#+..",
    "+#+.....+#+ .....+#+... ...++#++... ........+#+ +#+...+#+.. ........+#+ +##.....+#+ ...+##..... +#+.....+#+ ...++++++#+ .+#+..",
    ".##.....##. .....+#+... ..++#++.... +++.....+#+ +#########+ +++.....+#+ +##.....+#+ ...+#+..... +#+.....+#+ ........##. .++...",
    ".+#+...+#+. .....+#+... .++#+...... +##+...+##+ ++++++##+++ +##....+##+ .+#+...+##+ ...+#+..... +##.....+#+ .++....+#+. +#+...",
    ".+#+...+#+. .....+#+... .+#+....... .+#+...+#+. ......+#+.. .+#+...+#+. .+#++..+#+. ...+#+..... .+#+...+#+. .+#+..++#+. +#+...",
    "..+#+++#+.. .....+#+... +##++++++++ .+##+++##+. ......+#+.. .+##+++##+. ..+##++##+. ...##...... .+##+++##+. .+##++##+.. +#....",
    "..++###++.. .....+#+... +#########+ ..++###++.. ......+#+.. ..++###++.. ..++###++.. ..+##...... ..++###++.. ..++##++... #+....",
};
// Before February 2026 the letters were smaller and all equally wide.
constexpr const char *kMono[kRows] = {
    ".......... .......... .......... .......... .......... .......... .......... .......... .......... .......... ..........",
    ".+###+.... ..+#+..... +#####+... #####+.... ....+#.... #######+.. ..#####... ########.. .+####.... .####+.... ......+#..",
    "+#+.+#+... .+##+..... ++..++#+.. #+..+#+... ...+##.... #######+.. .##...#... ########.. +#+.+##... ##..##+... ......#+..",
    "#+...+#+.. +#+++..... .....+++.. .....+#... ..+##+.... #+........ ##........ ......++.. ##...+#... #....##... .....##...",
    "#+...+#+.. +..++..... .....+#+.. .....+#... ..++++.... #+........ #+........ .....+#... ##...+#... +....+#+.. ....+#....",
    "+...+#+#+. ...++..... .....+#+.. ....+#+... .+#++#.... #+........ #......... .....#+... +#+..#+... +....+#+.. ....#+...+",
    "+..+#++#+. ...++..... ....+#+... .++##+.... +#+.++.... ####+..... #.+##+.... ....##.... .+####.... +....##+.. ...+#....+",
    "+..++.+#+. ...++..... ...+#+.... .####+.... #+..++.... ++####+... ++##+##... ...+#..... ..###..... #...+###.. ...#+....+",
    "+.+#+.+#+. ...++..... ..+#+..... ....+##... #...++.... ....+##+.. ##....##.. ..+#+..... +##.##.... #####.#+.. ..##.....+",
    "+.#+..+#+. ...++..... .+#+...... .....+#+.. ++++##++.. .....+#+.. #+....+#.. ..#+...... ##...##... ..++..#+.. .+#.......",
    "##+...++.. ...++..... +++....... ......#+.. ########+. ......#+.. #.....+#.. .+#....... #+...+#+.. ......#+.. .#+.......",
    "##+...#+.. ...++..... +++....... ......#+.. ....++.... .....+#+.. #+....##.. .##....... #.....#+.. .....+#... +#........",
    "#+...+#+.. ...++..... ++........ .....+#+.. ....+#.... .....+#+.. ##...+#+.. .#+....... #+...+#+.. .....#+... #+........",
    "+#+++#+... +######+.. #######++. #+++##+... ....+#.... ##++##+... +##++##... .#+....... ##+++##... #++###.... #.........",
    ".+##++...+ ++++++++.+ ++++++++.+ ####+....+ ....++...+ +###+....+ ..###+...+ .++......+ .+###+...+ ####+....+ ..........",
};

struct Writing {
  const char *const *shapes;
  int digit, slash;   // width
  int above, around;  // from the bottom of the photo to the top of the digits; rows to look at above and below them
  double white, more; // share of the dots of the digits that must be white, and how much more than the dots around them
};
constexpr Writing kLarge = {kArial, 11, 6, 37, 6, .95, .12}, kSmall = {kMono, 10, 10, 25, 4, .55, .4};
constexpr int kMostWidth = 130, kMostHeight = 50; // of the texts with what is around

// What the old app wrote in the corner at the bottom right of a photo. Right and bottom: where the photo ends.
class OldDate {
public:
  OldDate(const Frame &frame, uint8_t rotation, int right, int bottom) : frame_(frame), rotation_(rotation), right_(right), bottom_(bottom) {
    native_ = {frame.width(), frame.height()};
  }

  // Year 0 if there is no date.
  Date read() {
    if (right_ < kMostWidth || bottom_ < kMostHeight)
      return {};
    const Date date = read(kLarge);
    return date.year ? date : read(kSmall);
  }

  // In pairs the text was spoiled, and cannot be read, but it has a black box.
  bool boxed() const {
    if (right_ < kMostWidth || bottom_ < kMostHeight)
      return false;
    int spoiled = 0, white = 0;
    for (int y = 4; y < 30; y++)
      for (int x = 2; x < 115; x++) {
        const uint8_t dot = ink(right_ - 120 + x, bottom_ - 34 + y);
        y >= 9 && y < 25 && dot == kWhite ? white++ : spoiled += dot != kBlack;
      }
    return spoiled <= 30 && white > 25 && white < 160;
  }

private:
  Date read(const Writing &writing) {
    w_ = &writing;
    on_ = on_white_ = off_ = off_white_ = 0;
    top_ = bottom_ - writing.above;
    int x = right_ - 17, last = -1;
    char text[11] = "";
    for (int i = 9; i >= 0; i--) { // from the right, where the large ones always end at the same point
      const bool slash = i == 4 || i == 7, large = w_ == &kLarge;
      x = large ? x - width(slash ? kSlash : 0) : right_ - 114 + int(i * 10.65 + .5);
      int best = kSlash, at = x;
      double highest = -INFINITY;
      for (int shape = slash ? kSlash : 0; shape <= (slash ? kSlash : 9); shape++)
        for (int move = large ? 0 : -1; move <= (large ? 0 : 1); move++) {
          const int moved = x + move + (large && shape == 1 && last == 1); // in 11 they are closer
          const double likely = likelihood(shape, moved);
          if (likely > highest)
            highest = likely, best = shape, at = moved;
        }
      count(best, at);
      text[i] = slash ? '/' : char('0' + best);
      x = at;
      last = slash ? -1 : best;
    }
    // Light photos are white everywhere: there must also be a difference from what is around.
    if (on_white_ < on_ * w_->white || double(on_white_) / on_ - double(off_white_) / off_ < w_->more)
      return {};
    int year = 0, month = 0, day = 0;
    std::sscanf(text, "%4d/%2d/%2d", &year, &month, &day);
    return label_for("", Date{int16_t(year), int8_t(month), int8_t(day), 0}).taken; // also checks that it exists
  }

  uint8_t ink(int x, int y) const {
    const Point p = to_native({x, y}, native_, rotation_);
    return frame_.get(p.x, p.y);
  }
  bool white(int x, int y) const { return ink(x, y) == kWhite; }
  char shape_at(int shape, int x, int y) const { return w_->shapes[y][shape * (w_->digit + 1) + x]; }
  int width(int shape) const { return shape == kSlash ? w_->slash : w_->digit; }

  double likelihood(int shape, int left) const {
    // How white the photo is there, seen above and below the digit.
    int around = 0, dots = 0;
    for (int x = 0; x < width(shape); x++)
      for (int y = -w_->around; y < kRows + w_->around; y++)
        if (y < 0 || y >= kRows)
          around += white(left + x, top_ + y), dots++;
    const double share = std::min(.97, std::max(.03, double(around) / dots));
    double sum = 0;
    for (int y = 0; y < kRows; y++)
      for (int x = 0; x < width(shape); x++) {
        const char c = shape_at(shape, x, y);
        const double chance = c == '#' ? .98 : c == '.' ? share : (share + 1) / 2;
        sum += std::log(white(left + x, top_ + y) ? chance : 1 - chance);
      }
    return sum;
  }

  void count(int shape, int left) {
    for (int y = 0; y < kRows; y++)
      for (int x = 0; x < width(shape); x++) {
        const char c = shape_at(shape, x, y);
        if (c == '#')
          on_++, on_white_ += white(left + x, top_ + y);
        else if (c == '.')
          off_++, off_white_ += white(left + x, top_ + y);
      }
  }

  const Frame &frame_;
  const uint8_t rotation_;
  const int right_, bottom_;
  const Writing *w_ = nullptr;
  Size native_;
  int top_ = 0, on_ = 0, on_white_ = 0, off_ = 0, off_white_ = 0;
};

// The old app called a pair combined_, its type, the two names and a code: combined_6c_IMG_1234_Sea_0a1b2c3d. The first name
// ends at the first _ that is not part of the names given by phones and cameras.
bool split_pair(const std::string &file, std::string &first, std::string &second) {
  if (file.rfind("combined_", 0) != 0)
    return false;
  static const std::regex kNames("((?:IMG_\\d{8}_\\d{6}|PXL_\\d{8}_\\d{9}|\\d{8}_\\d{6}|\\d{8}-_DSC|IMG_\\d{4}(?!\\d)|DSC_\\d{4})?[^_]*)_(.+)");
  const std::string both = label_for(file.c_str(), {}).name;
  std::smatch found;
  if (!std::regex_match(both, found, kNames) || found.str(1).empty())
    return false;
  first = found[1], second = found[2];
  return true;
}

// The dates that the old app drew, and what is known about the photos of the file.
bool look_at(const std::string &file, const Frame &frame, uint8_t rotation, PfrDetails &details) {
  const Size view = rotation & 1 ? Size{frame.height(), frame.width()} : Size{frame.width(), frame.height()};
  bool drawn = false;
  const auto add = [&](const std::string &name, const Date &seen) {
    PhotoLabel label = label_for(name.c_str(), {});
    details.add(label.name, label.taken.year ? label.taken : seen);
  };
  std::string first, second;
  if (!split_pair(file, first, second)) {
    const Date seen = OldDate(frame, rotation, view.w, view.h).read();
    add(file, seen);
    return seen.year;
  }
  for (int i = 0; i < 2; i++) { // one above the other, or side by side
    const int part = 2 - i;
    OldDate corner(frame, rotation, view.h > view.w ? view.w : view.w / part, view.h > view.w ? view.h / part : view.h);
    const Date seen = corner.read();
    drawn |= seen.year || corner.boxed();
    add((i ? second : first) + ".", seen); // what follows a dot is not part of the name
  }
  return drawn;
}

bool is_pfr(const fs::path &file) { return file.extension() == ".pfr1"; }

bool same_pixels(const Frame &a, const Frame &b) {
  return a.width() == b.width() && a.height() == b.height() && a.format() == b.format() && std::memcmp(a.data(), b.data(), a.bytes()) == 0;
}

// drawn: what the person says is already on the photos, or -1 to look at them. Empty if all went well.
std::string upgrade(const fs::path &file, int drawn, bool write, std::string &what) {
  what = file.filename().string();
  Frame frame;
  PfrHeader old;
  PfrDetails details;
  if (const Status status = read_pfr(file.string(), frame, old, &details); status != Status::Ok)
    return describe(status);
  const Panel *panel = panel_for(old);
  if (!panel)
    return "no matching panel";
  if (old.version >= 2 && details.count && old.thumbnail_len && drawn < 0) {
    what += ": already up to date";
    return "";
  }

  PfrHeader header = pfr_header_for(frame, old.rotation);
  header.origin = old.origin;
  header.drawn = old.drawn;
  // The names of the photos are in the one of the file, with what the old app added to them.
  if (!details.count && look_at(what, frame, old.rotation, details))
    header.drawn |= kDateDrawn;
  if (drawn >= 0)
    header.drawn = uint8_t(drawn);
  for (int i = 0; i < details.count; i++) {
    const Date &taken = details.photos[i].taken;
    char text[32] = "";
    if (taken.year)
      std::snprintf(text, sizeof(text), ", %04d-%02d-%02d", taken.year % 10000, taken.month % 100, taken.day % 100);
    what += std::string(i ? " + " : ": ") + details.photos[i].file + text;
  }
  if (header.drawn & kDateDrawn)
    what += ", date already on it";
  if (!write)
    return "";

  Buffer<uint8_t> out;
  JpegWriter small;
  if (shrink_frame(frame, old.rotation, *panel, small) != Status::Ok || !pfr_encode(frame, header, out, details, {small.data(), small.bytes()}))
    return describe(Status::OutOfMemory);
  // The file is the only copy of the photo: it is replaced only after reading the new one again.
  const fs::path next = file.string() + ".new";
  std::error_code error;
  const auto date = fs::last_write_time(file, error);
  Frame again;
  PfrHeader written;
  if (!write_file(next, out) || read_pfr(next.string(), again, written) != Status::Ok || !same_pixels(frame, again)) {
    fs::remove(next, error);
    return "cannot be written";
  }
  fs::last_write_time(next, date, error); // the lists of photos are sorted by date
  fs::rename(next, file, error);
  return error ? "cannot be replaced" : "";
}

} // namespace

int command_upgrade(const Args &args) {
  const std::string drawn = args.get("drawn", "look"), write = args.get("write", "yes");
  for (const auto &option : args.options)
    if (option.first != "drawn" && option.first != "write") {
      std::cerr << "Unknown option: --" << option.first << "\n";
      return 2;
    }
  if (args.files.empty() || (drawn != "look" && drawn != "date" && drawn != "none") || (write != "yes" && write != "no")) {
    std::cerr << "Usage: photoframe upgrade FILE.pfr1|FOLDER... [--drawn look|date|none] [--write yes|no]\n";
    return 2;
  }
  std::vector<std::string> problems;
  const std::vector<fs::path> files = find_files(args, is_pfr, problems);
  const size_t done = run_all(files.size(), usual_threads(), problems, [&](size_t i, std::string &what) {
    return upgrade(files[i], drawn == "look" ? -1 : drawn == "date" ? kDateDrawn : 0, write == "yes", what);
  });
  std::cout << done << " files" << (write == "yes" ? " up to date\n" : " looked at, nothing written\n");
  return tell(problems);
}
