// Updates .pfr1 files made by older versions of this tool and of the app, without changing a single dot of the image.
#include "files.h"
#include "photoframe/small.h"
#include <cmath>
#include <iostream>

namespace fs = std::filesystem;
using namespace pf;

namespace {

// The digits of the date that the old tool could draw at the bottom right, white on a darker box: Arial, 20 pixels.
// # is always white, . is the photo behind, + is the border between them.
constexpr int kRows = 15, kDigitWidth = 11, kSlashWidth = 6, kSlash = 10;
constexpr const char *kShapes[kRows] = {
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
constexpr int kRight = 7, kMargin = 10, kAbove = 10, kBoxHeight = 37, kBoxWidth = 113; // of the box and of the text in it

class OldDate {
public:
  OldDate(const Frame &frame, uint8_t rotation) : frame_(frame), rotation_(rotation) {
    native_ = {frame.width(), frame.height()};
    view_ = rotation & 1 ? Size{native_.h, native_.w} : native_;
  }

  // Year 0 if there is no date.
  Date read() {
    if (view_.w < kBoxWidth + kMargin || view_.h < kBoxHeight + kMargin)
      return {};
    top_ = view_.h - kMargin - kBoxHeight + kAbove;
    int x = view_.w - kMargin - kRight, right = -1;
    char text[11] = "";
    for (int i = 9; i >= 0; i--) { // from the right, where the box always ends at the same point
      const bool slash = i == 4 || i == 7;
      x -= slash ? kSlashWidth : kDigitWidth;
      int best = kSlash, at = x;
      double highest = -INFINITY;
      for (int shape = slash ? kSlash : 0; shape <= (slash ? kSlash : 9); shape++) {
        const int moved = x + (shape == 1 && right == 1); // in 11 they are closer
        const double likely = likelihood(shape, moved);
        if (likely > highest)
          highest = likely, best = shape, at = moved;
      }
      count(best, at);
      text[i] = slash ? '/' : char('0' + best);
      x = at;
      right = slash ? -1 : best;
    }
    // Light photos are white everywhere: there must also be a difference from what is around.
    if (on_white_ < on_ * .95 || double(on_white_) / on_ - double(off_white_) / off_ < .12)
      return {};
    int year = 0, month = 0, day = 0;
    std::sscanf(text, "%4d/%2d/%2d", &year, &month, &day);
    return label_for("", Date{int16_t(year), int8_t(month), int8_t(day), 0}).taken; // also checks that it exists
  }

private:
  bool white(int x, int y) const {
    const Point p = to_native({x, y}, native_, rotation_);
    return frame_.get(p.x, p.y) == kWhite;
  }
  static char shape_at(int shape, int x, int y) { return kShapes[y][shape * (kDigitWidth + 1) + x]; }
  static int width(int shape) { return shape == kSlash ? kSlashWidth : kDigitWidth; }

  double likelihood(int shape, int left) const {
    // How white the photo is there, seen above and below the digit.
    int around = 0, dots = 0;
    for (int x = 0; x < width(shape); x++)
      for (int y = -6; y < kRows + 6; y++)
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
  Size native_, view_;
  int top_ = 0, on_ = 0, on_white_ = 0, off_ = 0, off_white_ = 0;
};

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
  Date seen;
  if (drawn >= 0)
    header.drawn = uint8_t(drawn);
  else if (!details.count && !old.drawn && (seen = OldDate(frame, old.rotation).read()).year)
    header.drawn = kDateDrawn;
  if (!details.count) {
    // The name of the photo is the one of the file, without the code that the old app added to it.
    PhotoLabel label = label_for(what.c_str(), {});
    if (!label.taken.year)
      label.taken = seen;
    details.add(label.name, label.taken);
  }
  char text[64] = "";
  const Date &taken = details.photos[0].taken;
  if (taken.year)
    std::snprintf(text, sizeof(text), ", %04d-%02d-%02d", taken.year % 10000, taken.month % 100, taken.day % 100);
  what += std::string(": ") + details.photos[0].file + text;
  if (seen.year) {
    std::snprintf(text, sizeof(text), ", already on it: %04d-%02d-%02d", seen.year % 10000, seen.month % 100, seen.day % 100);
    what += text;
  } else if (header.drawn & kDateDrawn) {
    what += ", already on it";
  }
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
