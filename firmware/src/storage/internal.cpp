#include "storage/internal.h"
#include <LittleFS.h>
#include <mutex>
#include <unistd.h>

using namespace pf;

namespace internal {

constexpr char kPhoto[] = "/internal/photo.pfr1", kPhotoTemporary[] = "/internal/photo.tmp";
static std::mutex photo; // this file system does not replace a file while someone is reading it

bool start() {
  static bool ready = false;
  return ready = ready || LittleFS.begin(true, kFolder, 8, "internal");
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
  return ok;
}

bool read_photo(const Panel &panel, uint32_t look, Frame &frame) {
  std::lock_guard lock(photo);
  FileReader file;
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
  look = header.origin;
  const uint32_t tag = crc32(end, sizeof(end), header.rotation); // the same pixels may be turned
  return tag ? tag : 1;
}

void forget_look() {
  std::lock_guard lock(photo);
  uint8_t start[kPfrV2HeaderSize];
  PfrHeader header;
  FILE *file = fopen(kPhoto, "r+b");
  if (!file)
    return;
  if (fread(start, 1, sizeof(start), file) == sizeof(start) && pfr_read_header(start, sizeof(start), header) == Status::Ok) {
    header.origin = 0;
    pfr_write_header(header, start);
    rewind(file);
    fwrite(start, 1, sizeof(start), file);
  }
  fclose(file);
}

bool erase() { return LittleFS.format(); }

} // namespace internal
