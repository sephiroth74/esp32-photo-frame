#include "photoframe/library.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <initializer_list>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace pf {

static constexpr char kCopies[] = ".photoframe"; // divided into 16 groups: searching a long folder is slow on a card
static constexpr size_t kMostCopies = 2048;      // checked at a time
static constexpr int kMostDepth = 8;             // folders inside folders
static constexpr size_t kMostFullPath = PhotoPosition::kMostPath + 64;

// ---- Names ----

static char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
static bool digit(char c) { return c >= '0' && c <= '9'; }

static bool ends_with(const char *name, const char *extension) {
  const size_t length = std::strlen(name), tail = std::strlen(extension);
  if (length <= tail)
    return false;
  for (size_t i = 0; i < tail; i++)
    if (lower(name[length - tail + i]) != extension[i])
      return false;
  return true;
}

static bool is_pfr(const char *name) { return ends_with(name, ".pfr1"); }
static bool is_jpeg(const char *name) { return ends_with(name, ".jpg") || ends_with(name, ".jpeg"); }

static bool is_other_picture(const char *name) {
  for (const char *extension : {".heic", ".heif", ".png", ".webp", ".avif", ".gif", ".bmp", ".tif", ".tiff", ".dng"})
    if (ends_with(name, extension))
      return true;
  return false;
}

// The order people expect: photo 9 before photo 10, and no difference between capital and small letters.
static int compare_names(const char *a, const char *b) {
  const char *x = a, *y = b;
  while (*x && *y) {
    if (digit(*x) && digit(*y)) {
      while (*x == '0')
        x++;
      while (*y == '0')
        y++;
      size_t n = 0, m = 0;
      while (digit(x[n]))
        n++;
      while (digit(y[m]))
        m++;
      const int order = n != m ? (n < m ? -1 : 1) : std::memcmp(x, y, n);
      if (order)
        return order;
      x += n, y += m;
    } else {
      if (lower(*x) != lower(*y))
        return uint8_t(lower(*x)) < uint8_t(lower(*y)) ? -1 : 1;
      x++, y++;
    }
  }
  if (*x || *y)
    return *x ? 1 : -1;
  return std::strcmp(a, b);
}

static uint64_t mix(uint64_t v) {
  v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9u;
  v = (v ^ (v >> 27)) * 0x94D049BB133111EBu;
  return v ^ (v >> 31);
}

// Also the name of the converted copy.
static uint64_t hash_path(const char *path) {
  uint64_t hash = 0xCBF29CE484222325u;
  for (; *path; path++)
    hash = (hash ^ uint8_t(*path)) * 0x100000001B3u;
  return mix(hash);
}

static unsigned group_of(uint64_t name) { return unsigned(name >> 60); }

static bool parse_copy_name(const char *name, uint64_t &value) {
  value = 0;
  for (int i = 0; i < 16; i++) {
    const char c = lower(name[i]);
    if (!digit(c) && !(c >= 'a' && c <= 'f'))
      return false;
    value = value << 4 | uint64_t(digit(c) ? c - '0' : c - 'a' + 10);
  }
  return name[16] == '.';
}

// Adds "/name" to a path of the given capacity. false if it does not fit.
static bool append(char *path, size_t capacity, const char *name) {
  const size_t length = std::strlen(path), more = std::strlen(name);
  const bool slash = length > 0;
  if (length + slash + more >= capacity)
    return false;
  if (slash)
    path[length] = '/';
  std::memcpy(path + length + slash, name, more + 1);
  return true;
}

bool Library::full_path(const char *path, char *out) const {
  *out = 0;
  return append(out, kMostFullPath, config_.folder) && (!*path || append(out, kMostFullPath, path));
}

bool Library::copy_path(uint64_t name, const char *extension, char *out) const {
  char inside[64];
  std::snprintf(inside, sizeof(inside), "%s/%x/%08x%08x%s", kCopies, group_of(name), unsigned(name >> 32), unsigned(name & 0xFFFFFFFF),
                extension);
  return full_path(inside, out);
}

// ---- Which photo comes next ----

uint64_t Library::key_for(uint32_t round, const char *path) const {
  return config_.order == PhotoOrder::Random ? mix(hash_path(path) + round * 0x9E3779B97F4A7C15u) : 0;
}

bool Library::before(uint64_t key_a, const char *a, uint64_t key_b, const char *b) const {
  return key_a != key_b ? key_a < key_b : compare_names(a, b) < 0;
}

// Keeps the first kMostTries photos after the position, in order.
void Library::consider(const PhotoPosition &after, const char *path) {
  const uint64_t key = key_for(after.round, path);
  if (*after.path && !before(key_for(after.round, after.path), after.path, key, path))
    return;
  int at = found_count_;
  while (at > 0 && before(key, path, found_[at - 1].key, found_[at - 1].path))
    at--;
  if (at == kMostTries)
    return;
  found_count_ += found_count_ < kMostTries;
  for (int i = found_count_ - 1; i > at; i--)
    found_[i] = found_[i - 1];
  found_[at].key = key;
  std::strcpy(found_[at].path, path);
}

// path is a buffer as long as PhotoPosition::path: it is extended, and then put back as it was.
bool Library::scan_folder(const PhotoPosition &after, char *path, int depth) {
  char full[kMostFullPath];
  if (!full_path(path, full))
    return true;
  DIR *folder = opendir(full);
  if (!folder)
    return depth > 0; // a single folder that does not open is skipped
  const size_t length = std::strlen(path);
  bool ok = true;
  while (ok) {
    errno = 0;
    const dirent *entry = readdir(folder);
    if (!entry) {
      ok = errno == 0;
      break;
    }
    const char *name = entry->d_name;
    if (*name == '.' || !append(path, PhotoPosition::kMostPath, name)) // hidden, like the copies and the files left by macOS
      continue;
    int type = entry->d_type;
    if (type == DT_UNKNOWN) {
      struct stat info;
      if (full_path(path, full) && stat(full, &info) == 0)
        type = S_ISDIR(info.st_mode) ? DT_DIR : DT_REG;
    }
    if (type == DT_DIR) {
      if (depth < kMostDepth)
        ok = scan_folder(after, path, depth + 1);
    } else if (is_pfr(name) || is_jpeg(name)) {
      photos_++;
      if (is_pfr(name) || config_.convert)
        consider(after, path);
      if (copy_count_) {
        const uint64_t copy = hash_path(path);
        if (group_of(copy) == group_of(copies_[0].name))
          for (size_t i = 0; i < copy_count_; i++)
            copies_[i].used |= copies_[i].name == copy;
      }
    } else if (is_other_picture(name)) {
      others_++;
    }
    path[length] = 0;
  }
  closedir(folder);
  return ok;
}

bool Library::scan(const PhotoPosition &after) {
  found_count_ = 0;
  photos_ = others_ = 0;
  char path[PhotoPosition::kMostPath] = "";
  return scan_folder(after, path, 0);
}

bool Library::responds() const {
  DIR *folder = opendir(config_.folder);
  if (!folder)
    return false;
  errno = 0;
  const bool ok = readdir(folder) || errno == 0;
  closedir(folder);
  return ok;
}

Library::Result Library::next(PhotoPosition &position, Frame &frame) {
  outcome_ = {};
  if (!found_.resize(kMostTries)) {
    outcome_.status = Status::OutOfMemory;
    return Result::NoneReadable;
  }
  // Every time, one of the groups of copies is checked: those of deleted photos are deleted too.
  const uint64_t last = hash_path(position.path);
  const unsigned group = unsigned(mix(last + position.round) & 15);
  list_copies(group);
  bool new_round = false;
  for (int tries = 0; tries < kMostTries;) {
    if (!scan(position)) {
      copy_count_ = 0;
      return Result::Failed;
    }
    if (copy_count_)
      delete_unused(group);
    copy_count_ = 0;
    if (photos_ == 0)
      return others_ ? Result::NoneReadable : Result::NoPhotos;
    if (found_count_ == 0) {
      if (new_round)
        return Result::NoneReadable;
      new_round = true;
      position.round++;
      position.path[0] = 0;
      continue;
    }
    // A new round must not start from the photo that ended the previous one, unless no other can be opened.
    for (int i = 0; new_round && !position.path[0] && i + 1 < found_count_; i++)
      if (hash_path(found_[i].path) == last)
        std::swap(found_[i], found_[i + 1]);
    for (int i = 0; i < found_count_ && tries < kMostTries; i++) {
      std::strcpy(position.path, found_[i].path);
      const Status status = load(position, frame);
      if (status == Status::Ok)
        return Result::Shown;
      if (status == Status::ReadFailed && !responds())
        return Result::Failed;
      tries += !outcome_.known;
    }
  }
  return Result::NoneReadable;
}

// ---- One photo ----

Status Library::load(const PhotoPosition &position, Frame &frame) {
  outcome_ = {};
  return outcome_.status = open_photo(position.path, frame);
}

// Changes when the photo, the panel or the way to convert it change. 0 is for photos of unknown origin.
uint32_t Library::origin_of(const FileReader &file) const {
  const Panel &panel = *config_.panel;
  const RenderOptions &o = config_.options;
  const Palette &palette = o.palette ? *o.palette : *panel.ideal;
  uint32_t crc = crc32(reinterpret_cast<const uint8_t *>(panel.id), std::strlen(panel.id));
  crc = crc32(reinterpret_cast<const uint8_t *>(palette.colors), sizeof(InkColor) * palette.count, crc);
  const int64_t numbers[] = {kConversionVersion, int64_t(file.size()), file.modified(), o.rotation, int64_t(o.dither),
                             o.dest.x, o.dest.y, o.dest.w, o.dest.h};
  crc = crc32(reinterpret_cast<const uint8_t *>(numbers), sizeof(numbers), crc);
  const float values[] = {o.strength, o.brightness, o.contrast, o.saturation, o.focus.x, o.focus.y, o.focus.w, o.focus.h};
  crc = crc32(reinterpret_cast<const uint8_t *>(values), sizeof(values), crc);
  return crc ? crc : 1;
}

// origin: what the file must come from, 0 = anything.
Status Library::read_pfr(Reader &file, uint32_t origin, Frame &frame) const {
  PfrReader pfr(frame, config_.panel);
  Buffer<uint8_t> block;
  if (!block.resize(4096))
    return Status::OutOfMemory;
  bool first = true;
  while (const size_t count = file.read(block.data(), block.size())) {
    const Status status = pfr.feed(block.data(), count);
    if (status != Status::Ok)
      return status;
    if (first && origin && pfr.header().origin != origin)
      return Status::BadHeader;
    first = false;
  }
  return file.failed() ? Status::ReadFailed : pfr.finish();
}

Status Library::open_photo(const char *path, Frame &frame) {
  char full[kMostFullPath];
  FileReader file;
  if (!*path || !full_path(path, full))
    return Status::BadArgument;
  Status status = file.open(full);
  if (status != Status::Ok)
    return status;
  const uint64_t name = hash_path(path);
  const uint32_t origin = origin_of(file);

  // What happened the last time.
  FileReader copy;
  uint8_t failure[5];
  if (copy_path(name, ".bad", full) && copy.open(full) == Status::Ok && copy.read(failure, sizeof(failure)) == sizeof(failure) &&
      std::memcmp(failure, &origin, 4) == 0 && failure[4] != uint8_t(Status::Ok)) {
    outcome_.known = true;
    return Status(failure[4]);
  }
  if (is_pfr(path)) {
    status = read_pfr(file, 0, frame);
  } else if (!config_.convert) {
    return Status::UnsupportedPhoto;
  } else {
    if (copy_path(name, ".pfr1", full) && copy.open(full) == Status::Ok && read_pfr(copy, origin, frame) == Status::Ok) {
      outcome_.known = true;
      return Status::Ok;
    }
    copy.close();
    status = frame.create(*config_.panel);
    if (status == Status::Ok)
      status = config_.convert(file, *config_.panel, config_.options, frame);
    if (status == Status::Ok && config_.keep_copies)
      outcome_.saved = save(name, origin, frame);
  }
  if (file.failed())
    return Status::ReadFailed;
  // Memory may be enough the next time, the other problems do not solve themselves.
  if (status != Status::Ok && status != Status::OutOfMemory && status != Status::ReadFailed && config_.keep_copies)
    save_failure(name, origin, status);
  return status;
}

// ---- Copies ----

// Writes a whole file, or nothing: if the power goes out halfway, only a .tmp is left. The parts are written one after the other.
struct Part {
  const uint8_t *data;
  size_t bytes;
};

static bool write_file(const char *temporary, const char *path, const Part *parts, int count) {
  const int file = ::open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (file < 0)
    return false;
  constexpr size_t kBlock = 16 * 1024;
  Buffer<uint8_t> block; // small blocks are slow, and the card cannot take data directly from every kind of memory
  bool ok = block.resize(kBlock);
  size_t filled = 0;
  for (int i = 0; ok && i < count; i++)
    for (size_t done = 0; ok && done < parts[i].bytes;) {
      const size_t left = parts[i].bytes - done, some = left < kBlock - filled ? left : kBlock - filled;
      std::memcpy(block.data() + filled, parts[i].data + done, some);
      filled += some, done += some;
      if (filled == kBlock) {
        ok = ::write(file, block.data(), filled) == ssize_t(filled);
        filled = 0;
      }
    }
  ok = ok && (filled == 0 || ::write(file, block.data(), filled) == ssize_t(filled));
  ok = fsync(file) == 0 && ok;
  ok = ::close(file) == 0 && ok;
  if (ok) {
    ::unlink(path); // on a FAT card a file cannot take the place of another
    ok = ::rename(temporary, path) == 0;
  }
  if (!ok)
    ::unlink(temporary);
  return ok;
}

bool Library::save(uint64_t name, uint32_t origin, const Frame &frame) const {
  PfrHeader header = pfr_header_for(frame, config_.options.rotation);
  header.origin = origin;
  uint8_t start[kPfrV2HeaderSize], end[kPfrTrailerSize];
  pfr_write_header(header, start);
  const uint32_t crc = crc32(frame.data(), frame.bytes());
  for (int i = 0; i < 4; i++)
    end[i] = uint8_t(crc >> (8 * i));
  const Part parts[] = {{start, sizeof(start)}, {frame.data(), frame.bytes()}, {end, sizeof(end)}};
  char temporary[kMostFullPath], path[kMostFullPath];
  if (!copy_path(name, ".tmp", temporary) || !copy_path(name, ".pfr1", path))
    return false;
  return write_file(temporary, path, parts, 3) || (make_folders(name) && write_file(temporary, path, parts, 3));
}

bool Library::save_failure(uint64_t name, uint32_t origin, Status status) const {
  uint8_t content[5];
  std::memcpy(content, &origin, 4);
  content[4] = uint8_t(status);
  const Part part = {content, sizeof(content)};
  char temporary[kMostFullPath], path[kMostFullPath];
  if (!copy_path(name, ".tmp", temporary) || !copy_path(name, ".bad", path))
    return false;
  return write_file(temporary, path, &part, 1) || (make_folders(name) && write_file(temporary, path, &part, 1));
}

bool Library::make_folders(uint64_t name) const {
  char inside[32], full[kMostFullPath];
  if (!full_path(kCopies, full))
    return false;
  mkdir(full, 0777);
  std::snprintf(inside, sizeof(inside), "%s/%x", kCopies, group_of(name));
  return full_path(inside, full) && mkdir(full, 0777) == 0;
}

// Calls use(full path, name) for the files of a group made by save() and save_failure().
template <typename Use> static void for_each_copy(char *folder, Use use) {
  DIR *entries = opendir(folder);
  if (!entries)
    return;
  const size_t length = std::strlen(folder);
  while (const dirent *entry = readdir(entries)) {
    uint64_t name;
    if (parse_copy_name(entry->d_name, name) && append(folder, kMostFullPath, entry->d_name))
      use(folder, name);
    folder[length] = 0;
  }
  closedir(entries);
}

void Library::list_copies(unsigned group) {
  copy_count_ = 0;
  char inside[32], folder[kMostFullPath];
  std::snprintf(inside, sizeof(inside), "%s/%x", kCopies, group);
  if (!config_.keep_copies || !full_path(inside, folder) || !copies_.resize(kMostCopies))
    return;
  for_each_copy(folder, [&](const char *, uint64_t name) {
    if (copy_count_ < kMostCopies)
      copies_[copy_count_++].name = name;
  });
}

void Library::delete_unused(unsigned group) const {
  char inside[32], folder[kMostFullPath];
  std::snprintf(inside, sizeof(inside), "%s/%x", kCopies, group);
  if (!full_path(inside, folder))
    return;
  for (size_t i = 0; i < copy_count_; i++)
    if (!copies_[i].used)
      for (const char *extension : {".pfr1", ".bad", ".tmp"}) {
        char path[kMostFullPath];
        if (copy_path(copies_[i].name, extension, path))
          ::unlink(path);
      }
}

} // namespace pf
