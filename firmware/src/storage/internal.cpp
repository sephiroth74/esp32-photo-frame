#include "storage/internal.h"
#include "hardware.h"
#include <LittleFS.h>
#include <cerrno>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

using namespace pf;

namespace internal {

constexpr char kPhoto[] = "/internal/photo.pfr1", kPhotoTemporary[] = "/internal/photo.tmp";
// It is there when the photo must be converted again. Changing even one byte at the start of the copy would write all of it
// again, which takes three seconds.
constexpr char kOutdated[] = "/internal/photo.old";
static std::mutex photo; // this file system does not replace a file while someone is reading it

static bool is_outdated() { // access() does not work here
  struct stat there;
  return stat(kOutdated, &there) == 0;
}

bool start() {
  static bool ready = false;
  return ready = ready || LittleFS.begin(true, kFolder, 8, "internal");
}

bool start_photos() { return start() && (mkdir(kPhotos, 0777) == 0 || errno == EEXIST); }

// The copy of the photo on the display is written again before the old one is deleted. The rest is for settings, state and
// what people adjust for single photos.
size_t room() {
  constexpr size_t kRest = 128 * 1024;
  const Panel &panel = *find_panel(PF_PANEL);
  struct stat copy;
  const size_t one = Frame::stride_for(panel.width, pixel_format(panel.mode)) * panel.height;
  const size_t there = stat(kPhoto, &copy) == 0 ? std::min(size_t(copy.st_size), one) : 0, needed = kRest + 2 * one - there;
  const size_t free = LittleFS.totalBytes() - LittleFS.usedBytes();
  return free > needed ? free - needed : 0;
}

void usage(unsigned &used, unsigned &total) {
  used = unsigned(LittleFS.usedBytes() / 1024);
  total = unsigned(LittleFS.totalBytes() / 1024);
}

bool save_photo(const Frame &frame, uint8_t rotation, uint32_t look) {
  PfrHeader header = pfr_header_for(frame, rotation);
  header.origin = look;
  std::lock_guard lock(photo);
  const bool ok = pfr_save(kPhotoTemporary, kPhoto, frame, header);
  if (!ok)
    unlink(kPhoto); // the previous one is no longer on the display
  if (is_outdated())
    unlink(kOutdated);
  return ok;
}

bool read_photo(const Panel &panel, uint32_t look, Frame &frame) {
  std::lock_guard lock(photo);
  FileReader file;
  if (look && is_outdated())
    return false;
  return file.open(kPhoto) == Status::Ok && pfr_load(file, panel, look, frame) == Status::Ok;
}

bool read_photo(Buffer<uint8_t> &content) {
  std::lock_guard lock(photo);
  FileReader file;
  return file.open(kPhoto) == Status::Ok && content.resize(file.size()) && file.read(content.data(), content.size()) == content.size();
}

uint32_t photo_tag(uint32_t &look) {
  std::lock_guard lock(photo);
  FileReader file;
  uint8_t start[kPfrV2HeaderSize], end[kPfrTrailerSize];
  PfrHeader header;
  if (file.open(kPhoto) != Status::Ok || file.read(start, sizeof(start)) != sizeof(start) ||
      pfr_read_header(start, sizeof(start), header) != Status::Ok || !file.seek(header.file_size() - sizeof(end)) ||
      file.read(end, sizeof(end)) != sizeof(end))
    return 0;
  look = is_outdated() ? 0 : header.origin;
  const uint32_t tag = crc32(end, sizeof(end), header.rotation); // the same pixels may be turned
  return tag ? tag : 1;
}

void forget_look() {
  std::lock_guard lock(photo);
  if (FILE *file = fopen(kOutdated, "w"))
    fclose(file);
}

bool erase() { return LittleFS.format(); }

} // namespace internal
