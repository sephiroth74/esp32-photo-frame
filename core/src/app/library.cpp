#include "photoframe/library.h"
#include <algorithm>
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
// Raise it when more photos can be opened: those skipped until then are tried again.
static constexpr uint8_t kReadingVersion = 2;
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
static bool is_photo(const char *name) { return ends_with(name, ".jpg") || ends_with(name, ".jpeg") || ends_with(name, ".png"); }

static bool is_other_picture(const char *name) {
  for (const char *extension : {".heic", ".heif", ".webp", ".avif", ".gif", ".bmp", ".tif", ".tiff", ".dng"})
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

uint64_t Library::fingerprint(const char *path) { return hash_path(path); }
bool Library::prepared(const char *path) { return is_pfr(path); }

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

// Keeps the first kWindow photos after the position, in order.
void Library::consider(const PhotoPosition &after, const char *path) {
  const uint64_t key = key_for(after.round, path);
  if (*after.path && !before(key_for(after.round, after.path), after.path, key, path))
    return;
  int at = found_count_;
  while (at > 0 && before(key, path, found_[at - 1].key, found_[at - 1].path))
    at--;
  if (at == kWindow)
    return;
  found_count_ += found_count_ < kWindow;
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
    struct stat info = {};
    const bool known = (type == DT_UNKNOWN || (listing_ && type != DT_DIR)) && full_path(path, full) && stat(full, &info) == 0;
    if (type == DT_UNKNOWN && known)
      type = S_ISDIR(info.st_mode) ? DT_DIR : DT_REG;
    if (type == DT_DIR) {
      if (depth < kMostDepth)
        ok = scan_folder(after, path, depth + 1);
    } else if (listing_) {
      if (known && (is_pfr(name) || is_photo(name) || is_other_picture(name)))
        photos_++, list_one(path, full, size_t(info.st_size), int64_t(info.st_mtime));
    } else if (is_pfr(name) || is_photo(name)) {
      photos_++;
      if (is_pfr(name) ? !only_originals_ : config_.convert != nullptr)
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
  if (!*config_.inside)
    return scan_folder(after, path, 0);
  // That folder may have been deleted: in that case there are no photos, as long as the card responds.
  return append(path, sizeof(path), config_.inside) && scan_folder(after, path, 1) && (photos_ > 0 || responds());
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

// The position in found_, or -1.
int Library::find(uint64_t name, int from) const {
  for (int i = from; i < found_count_; i++)
    if (hash_path(found_[i].path) == name)
      return i;
  return -1;
}

Library::Result Library::next(PhotoPosition &position, Frame &frame) {
  outcome_ = {};
  if (!found_.resize(kWindow)) {
    outcome_.status = Status::OutOfMemory;
    return Result::NoneReadable;
  }
  // Every time, one of the groups of copies is checked: those of deleted photos are deleted too.
  const uint64_t last = hash_path(position.path), last_partner = position.partner;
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
      position.partner = 0;
      continue;
    }
    // A new round must not start from the photos that ended the previous one, unless no other can be opened: they come last.
    const bool first = new_round && !position.path[0];
    for (int step = 0; step < (first ? 2 : 1) * found_count_ && tries < kMostTries; step++) {
      const int i = step % found_count_;
      const uint64_t name = hash_path(found_[i].path);
      if (first && (name == last || name == last_partner) != (step >= found_count_))
        continue;
      std::strcpy(position.path, found_[i].path);
      if (position.partner && position.partner == name) {
        position.partner = 0;
        continue;
      }
      Companion companion;
      look_for(position.path, companion);
      if (companion.second) // it is shown when it is the turn of the other one
        continue;
      // Until the partner of a previous photo has been skipped there are no other pairs: only one can be remembered.
      const bool waiting = position.partner && find(position.partner, i + 1) >= 0;
      const Status status = open(position, companion, {i + 1, waiting ? 0 : found_count_}, frame);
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

Status Library::load(PhotoPosition &position, Frame &frame) {
  found_count_ = 0;
  Companion companion;
  look_for(position.path, companion);
  if (*position.path && !companion.found && way_for(hash_path(position.path)).pairs && found_.resize(kWindow))
    scan(position);
  const int partner = position.partner ? find(position.partner, 0) : -1;
  return open(position, companion, partner >= 0 ? Others{partner, partner + 1} : Others{0, found_count_}, frame);
}

bool Library::example(const PhotoPosition &position, bool only_turned, int n, char (&path)[PhotoPosition::kMostPath],
                      PhotoLabel &label) {
  if (!config_.convert || !found_.resize(kWindow))
    return false;
  if (*position.path && is_photo(position.path) && is_example(position.path, only_turned, label) && n-- == 0) {
    std::strcpy(path, position.path);
    return true;
  }
  if (Companion companion; only_turned) {
    look_for(position.path, companion);
    if (companion.found && is_example(companion.path, true, label) && n-- == 0) {
      std::strcpy(path, companion.path);
      return true;
    }
  }
  only_originals_ = true;
  bool found = false;
  // From the position to the end, then from the start to the position.
  for (const bool again : {false, true}) {
    if (found || (again && !*position.path) || !scan(again ? PhotoPosition{position.round, "", 0} : position))
      break;
    for (int i = 0; i < found_count_ && !found; i++) {
      const Found &one = found_[i];
      if (again && !before(one.key, one.path, key_for(position.round, position.path), position.path))
        break;
      found = is_example(one.path, only_turned, label) && n-- == 0;
      if (found)
        std::strcpy(path, one.path);
    }
  }
  only_originals_ = false;
  return found;
}

bool Library::is_example(const char *path, bool only_turned, PhotoLabel &label) const {
  char full[kMostFullPath];
  FileReader file;
  PhotoInfo info;
  Status failure;
  if (!full_path(path, full) || file.open(full) != Status::Ok || !read_info(file, info) || too_large(file, info) ||
      known_failure(hash_path(path), origin_of(file, way_for(hash_path(path)).options), failure) || (only_turned && !turned(info)))
    return false;
  label = label_for(path, info.taken);
  return true;
}

// Changes when the photo, the panel or the way to convert it change. 0 is for photos of unknown origin.
uint32_t Library::origin_of(const FileReader &file, const RenderOptions &o) const {
  const Panel &panel = *config_.panel;
  const Palette &palette = o.palette ? *o.palette : *panel.ideal;
  uint32_t crc = crc32(reinterpret_cast<const uint8_t *>(panel.id), std::strlen(panel.id));
  crc = crc32(reinterpret_cast<const uint8_t *>(palette.colors), sizeof(InkColor) * palette.count, crc);
  const int64_t numbers[] = {kConversionVersion, int64_t(file.size()), file.modified(), o.rotation, int64_t(o.dither),
                             o.dest.x, o.dest.y, o.dest.w, o.dest.h, o.whole_if_turned};
  crc = crc32(reinterpret_cast<const uint8_t *>(numbers), sizeof(numbers), crc);
  const float values[] = {o.strength, o.brightness, o.contrast, o.saturation, o.focus.x, o.focus.y, o.focus.w, o.focus.h};
  crc = crc32(reinterpret_cast<const uint8_t *>(values), sizeof(values), crc);
  return crc ? crc : 1;
}

// A .pfr1 file may say which photos it was made from. Otherwise there is only its own name.
PhotoLabels labels_of(const PfrHeader &header, const PfrDetails &details, const char *path) {
  PhotoLabels labels = {label_for(path, {}), {}};
  for (int i = 0; i < details.count; i++) {
    PhotoLabel &label = i ? labels.second : labels.first;
    label = label_for(*details.photos[i].file ? details.photos[i].file : path, details.photos[i].taken);
    label.drawn = header.drawn;
  }
  labels.first.drawn = header.drawn;
  return labels;
}

// Opens the photo at position. If it makes a pair, the partner is written there, unless people chose it: then it is known.
Status Library::open(PhotoPosition &position, const Companion &companion, Others others, Frame &frame) {
  outcome_ = {};
  PhotoPaths &paths = outcome_.paths;
  const char *path = std::strcpy(paths.first, companion.second ? companion.path : position.path);
  char full[kMostFullPath];
  FileReader file;
  if (!*path || !full_path(path, full))
    return outcome_.status = Status::BadArgument;
  Status &status = outcome_.status;
  status = file.open(full);
  if (status != Status::Ok)
    return status;
  PhotoInfo info;
  const bool readable = is_photo(path) && read_info(file, info);
  outcome_.labels.first = label_for(path, info.taken);
  if (is_photo(path) && config_.convert && too_large(file, info)) { // nothing is written: the limits may change
    outcome_.known = true;
    return status = Status::PhotoTooLarge;
  }
  const uint64_t name = hash_path(path);
  const Way way = way_for(name);
  const uint32_t origin = origin_of(file, way.options);
  if (known_failure(name, origin, status)) {
    outcome_.known = true;
    return status;
  }
  First first = {file, name, origin, way.options};
  const auto in_a_pair = [&] {
    if (companion.found)
      return open_with(first, companion.second ? position.path : companion.path, frame, status) == Tried::Done;
    return way.pairs && readable && turned(info) && open_pair(first, others, frame, position.partner, status);
  };
  if (is_pfr(path)) {
    PfrHeader header;
    PfrDetails details;
    if (pfr_read_info(file, header, details) == Status::Ok)
      outcome_.labels = labels_of(header, details, path);
    status = file.seek(0) ? pfr_load(file, *config_.panel, 0, frame) : Status::ReadFailed;
  } else if (!config_.convert) {
    return status = Status::UnsupportedPhoto;
  } else if (!in_a_pair()) {
    if (read_copy(name, origin, frame)) {
      outcome_.known = true;
      return status = Status::Ok;
    }
    status = file.seek(0) ? frame.create(*config_.panel) : Status::ReadFailed;
    if (status == Status::Ok)
      status = config_.convert(file, *config_.panel, way.options, frame);
    outcome_.converted = status == Status::Ok;
    if (status == Status::Ok && config_.keep_copies)
      outcome_.saved = save(name, origin, frame);
  }
  if (file.failed())
    return status = Status::ReadFailed;
  note_failure(name, origin, status);
  return status;
}

// Looks for the other photo and draws both. false if there is no other photo: the first one is shown alone. Otherwise status
// tells how the first one went.
bool Library::open_pair(First &first, Others others, Frame &frame, uint64_t &partner, Status &status) {
  constexpr int kMostFailures = 3;
  int failures = 0;
  for (int i = others.from; i < others.to && failures < kMostFailures; i++) {
    const char *path = found_[i].path;
    const uint64_t name = hash_path(path);
    const Way way = way_for(name);
    if (!way.pairs)
      continue;
    if (way.joined) {
      Companion companion;
      look_for(path, companion);
      if (companion.found)
        continue;
    }
    const Tried tried = open_with(first, path, frame, status);
    if (tried == Tried::Done) {
      if (outcome_.pair)
        partner = name;
      return true;
    }
    failures += tried == Tried::Failed;
  }
  return false;
}

// Draws the two photos. The copy has the name of the first one, and is good only for these two together. Done: status tells how
// the first one went, and if it is Ok there is a pair. Otherwise the other one cannot be used.
Library::Tried Library::open_with(First &first, const char *path, Frame &frame, Status &status) {
  const Panel &panel = *config_.panel;
  const Size viewer = panel.viewer(config_.options.rotation);
  char full[kMostFullPath];
  FileReader other;
  if (!is_photo(path) || !full_path(path, full) || other.open(full) != Status::Ok)
    return Tried::Unsuitable;
  const uint64_t name = hash_path(path);
  const Way way = way_for(name);
  const uint32_t origin = origin_of(other, way.options);
  Status other_status;
  PhotoInfo info;
  if (known_failure(name, origin, other_status) || !read_info(other, info) || !turned(info) || too_large(other, info))
    return Tried::Unsuitable;
  const uint32_t parts[] = {first.origin, origin, uint32_t(name >> 32), uint32_t(name)};
  const uint32_t crc = crc32(reinterpret_cast<const uint8_t *>(parts), sizeof(parts)), both = crc ? crc : 1;
  const auto done = [&] {
    outcome_.pair = true;
    outcome_.labels.second = label_for(path, info.taken);
    std::strcpy(outcome_.paths.second, path);
    return Tried::Done;
  };
  if (read_copy(first.name, both, frame)) {
    outcome_.known = true;
    status = Status::Ok;
    return done();
  }
  RenderOptions halves[2] = {first.options, way.options};
  for (int i = 0; i < 2; i++)
    halves[i].dest = pair_slot(viewer, i, pair_gap(panel));
  // The other one goes first: if it cannot be opened, no time has been spent on this one yet.
  status = frame.create(panel);
  if (status != Status::Ok)
    return Tried::Done;
  other_status = other.seek(0) ? config_.convert(other, panel, halves[1], frame) : Status::ReadFailed;
  if (other_status != Status::Ok) {
    if (!other.failed())
      note_failure(name, origin, other_status);
    return Tried::Failed;
  }
  status = first.file.seek(0) ? config_.convert(first.file, panel, halves[0], frame) : Status::ReadFailed;
  if (status != Status::Ok)
    return Tried::Done;
  outcome_.converted = true;
  outcome_.saved = config_.keep_copies && save(first.name, both, frame);
  return done();
}

// ---- Photos that people put together ----

// Both must say so: in the meantime one may have been deleted, or replaced by another photo with the same name.
bool Library::chosen_with(const char *path, PhotoOwn &own) const {
  own = read_own(hash_path(path));
  if (!*own.with)
    return false;
  const PhotoOwn other = read_own(hash_path(own.with));
  return !std::strcmp(other.with, path) && other.second != own.second;
}

// It can be one of a pair: the frame converts it, and it is turned the other way.
bool Library::shares(const char *path) const {
  PhotoLabel label;
  return config_.convert && is_photo(path) && valid(path) && is_example(path, true, label);
}

void Library::look_for(const char *path, Companion &companion) const {
  PhotoOwn own;
  if (!*path || !chosen_with(path, own))
    return;
  const size_t length = std::strlen(config_.inside);
  if ((length && (std::strncmp(own.with, config_.inside, length) || own.with[length] != '/')) || !shares(path) || !shares(own.with))
    return;
  companion.found = true;
  companion.second = own.second;
  std::strcpy(companion.path, own.with);
}

bool Library::leave(const char *path) const {
  PhotoOwn own;
  if (chosen_with(path, own)) {
    PhotoOwn other = read_own(hash_path(own.with));
    other.with[0] = 0, other.second = false;
    if (!set_own(own.with, other))
      return false;
  }
  if (!*own.with)
    return true;
  own.with[0] = 0, own.second = false;
  return set_own(path, own);
}

Status Library::join(const char *first, const char *second) const {
  if (!valid(first) || (*second && (!std::strcmp(first, second) || !shares(first) || !shares(second))))
    return Status::BadArgument;
  if (!leave(first) || (*second && !leave(second)))
    return Status::WriteFailed;
  for (int i = 0; i < 2 && *second; i++) {
    const char *path = i ? second : first;
    PhotoOwn own = read_own(hash_path(path));
    std::strcpy(own.with, i ? first : second);
    own.second = i;
    if (!set_own(path, own))
      return Status::WriteFailed;
  }
  return Status::Ok;
}

bool Library::too_large(const Reader &file, const PhotoInfo &info) const {
  return file.size() > config_.limits.bytes || int64_t(info.stored.w) * info.stored.h > config_.limits.pixels;
}

bool Library::turned(const PhotoInfo &info) const {
  return wants_pair(config_.panel->viewer(config_.options.rotation), upright_size(info.stored, info.orientation));
}

// ---- Copies ----

bool Library::save(uint64_t name, uint32_t origin, const Frame &frame) const {
  PfrHeader header = pfr_header_for(frame, config_.options.rotation);
  header.origin = origin;
  char temporary[kMostFullPath], path[kMostFullPath];
  if (!copy_path(name, ".tmp", temporary) || !copy_path(name, ".pfr1", path))
    return false;
  return pfr_save(temporary, path, frame, header) || (make_folders(name) && pfr_save(temporary, path, frame, header));
}

bool Library::read_copy(uint64_t name, uint32_t origin, Frame &frame) const {
  char full[kMostFullPath];
  FileReader copy;
  return copy_path(name, ".pfr1", full) && copy.open(full) == Status::Ok && pfr_load(copy, *config_.panel, origin, frame) == Status::Ok;
}

// How it went the last time, if the photo could not be opened and has not changed since.
bool Library::known_failure(uint64_t name, uint32_t origin, Status &status) const {
  char full[kMostFullPath];
  FileReader file;
  uint8_t failure[6];
  if (!copy_path(name, ".bad", full) || file.open(full) != Status::Ok || file.read(failure, sizeof(failure)) != sizeof(failure) ||
      std::memcmp(failure, &origin, 4) != 0 || failure[4] == uint8_t(Status::Ok) || failure[5] != kReadingVersion)
    return false;
  status = Status(failure[4]);
  return true;
}

void Library::note_failure(uint64_t name, uint32_t origin, Status status) const {
  // Memory may be enough the next time, the other problems do not solve themselves.
  if (status != Status::Ok && status != Status::OutOfMemory && status != Status::ReadFailed && config_.keep_copies)
    save_failure(name, origin, status);
}

bool Library::save_failure(uint64_t name, uint32_t origin, Status status) const {
  uint8_t content[6];
  std::memcpy(content, &origin, 4);
  content[4] = uint8_t(status);
  content[5] = kReadingVersion;
  const FilePart part = {content, sizeof(content)};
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

// ---- Folders ----

struct FolderList {
  const char *root;
  FolderName *names;
  int most, count = 0;

  // true if there are photos in path, which is a buffer as long as FolderName::path: it is extended, and then put back as it was.
  bool look(char *path, int depth) {
    char full[kMostFullPath] = "";
    if (!append(full, sizeof(full), root) || (*path && !append(full, sizeof(full), path)))
      return false;
    DIR *folder = opendir(full);
    if (!folder)
      return false;
    const size_t length = std::strlen(path), base = std::strlen(full);
    bool photos = false;
    while (const dirent *entry = readdir(folder)) {
      const char *name = entry->d_name;
      if (*name == '.')
        continue;
      int type = entry->d_type;
      if (type == DT_UNKNOWN) {
        struct stat info;
        if (append(full, sizeof(full), name) && stat(full, &info) == 0)
          type = S_ISDIR(info.st_mode) ? DT_DIR : DT_REG;
        full[base] = 0;
      }
      if (type != DT_DIR) {
        photos = photos || is_pfr(name) || is_photo(name);
      } else if (depth < kMostDepth && append(path, sizeof(FolderName), name)) {
        photos = look(path, depth + 1) || photos;
        path[length] = 0;
      }
    }
    closedir(folder);
    if (photos && *path)
      add(path);
    return photos;
  }

  void add(const char *path) {
    int at = count;
    while (at > 0 && compare_names(path, names[at - 1].path) < 0)
      at--;
    if (at == most)
      return;
    count += count < most;
    for (int i = count - 1; i > at; i--)
      names[i] = names[i - 1];
    std::strcpy(names[at].path, path);
  }
};

int list_folders(const char *folder, FolderName *names, int most) {
  FolderList list = {folder, names, most};
  FolderName name = {};
  list.look(name.path, 0);
  return list.count;
}

void Library::list_copies(unsigned group) {
  copy_count_ = 0; // with config_.inside, the other photos are not seen: nothing can be said about their copies
  char inside[32], folder[kMostFullPath];
  std::snprintf(inside, sizeof(inside), "%s/%x", kCopies, group);
  if (!config_.keep_copies || *config_.inside || !full_path(inside, folder) || !copies_.resize(kMostCopies))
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
      forget(copies_[i].name);
}

void Library::forget(uint64_t name) const {
  for (const char *extension : {".pfr1", ".bad", ".own", ".tmp"}) {
    char path[kMostFullPath];
    if (copy_path(name, extension, path))
      ::unlink(path);
  }
}

// ---- What people adjusted for one photo ----

// Version, fit, dithering, 1 if the other photo goes first, four numbers as they are in memory, path of the other photo.
// Version 1 had only fit and the first three numbers.
static constexpr uint8_t kOwnVersion = 2, kNoDither = 0xFF;
static constexpr size_t kOwnBytes = 4 + 4 * sizeof(float), kOldOwnBytes = 2 + 3 * sizeof(float);

PhotoOwn Library::read_own(uint64_t name) const {
  PhotoOwn own;
  char full[kMostFullPath];
  FileReader file;
  uint8_t data[kOwnBytes];
  if (!copy_path(name, ".own", full) || file.open(full) != Status::Ok)
    return own;
  const size_t bytes = file.read(data, sizeof(data));
  const bool old = bytes == kOldOwnBytes && data[0] == 1;
  if ((!old && (bytes < kOwnBytes || data[0] != kOwnVersion)) || data[1] > uint8_t(PhotoOwn::Fit::Whole))
    return own;
  own.fit = PhotoOwn::Fit(data[1]);
  float *const values[] = {&own.brightness, &own.contrast, &own.saturation, &own.strength};
  for (int i = 0; i < (old ? 3 : 4); i++) {
    std::memcpy(values[i], data + (old ? 2 : 4) + i * sizeof(float), sizeof(float));
    if (!(*values[i] >= 0 && *values[i] <= 10))
      *values[i] = PhotoOwn::kSame;
  }
  if (old)
    return own;
  if (data[2] <= uint8_t(Dither::Ordered))
    own.dither = data[2];
  own.with[file.read(reinterpret_cast<uint8_t *>(own.with), sizeof(own.with) - 1)] = 0;
  if (!valid(own.with))
    own.with[0] = 0;
  own.second = *own.with && data[3] == 1;
  return own;
}

PhotoOwn Library::own(const char *path) const {
  PhotoOwn own;
  if (!chosen_with(path, own))
    own.with[0] = 0, own.second = false;
  return own;
}

bool Library::set_own(const char *path, const PhotoOwn &own) const {
  const uint64_t name = hash_path(path);
  char temporary[kMostFullPath], full[kMostFullPath];
  if (!valid(path) || !copy_path(name, ".tmp", temporary) || !copy_path(name, ".own", full))
    return false;
  if (own == PhotoOwn{})
    return ::unlink(full) == 0 || errno == ENOENT;
  uint8_t data[kOwnBytes] = {kOwnVersion, uint8_t(own.fit), own.dither < 0 ? kNoDither : uint8_t(own.dither), own.second};
  const float values[] = {own.brightness, own.contrast, own.saturation, own.strength};
  std::memcpy(data + 4, values, sizeof(values));
  const FilePart parts[] = {{data, sizeof(data)}, {reinterpret_cast<const uint8_t *>(own.with), std::strlen(own.with)}};
  const int count = *own.with ? 2 : 1;
  return write_file(temporary, full, parts, count) || (make_folders(name) && write_file(temporary, full, parts, count));
}

Library::Way Library::way_for(uint64_t name) const {
  using Fit = PhotoOwn::Fit;
  const PhotoOwn own = read_own(name);
  Way way = {config_.options, config_.pairs, *own.with != 0};
  if (own.brightness >= 0)
    way.options.brightness = own.brightness;
  if (own.contrast >= 0)
    way.options.contrast = own.contrast;
  if (own.saturation >= 0)
    way.options.saturation = own.saturation;
  if (own.strength >= 0)
    way.options.strength = own.strength;
  if (own.dither >= 0)
    way.options.dither = Dither(own.dither);
  if (own.fit != Fit::Same) {
    way.pairs = own.fit == Fit::Pairs;
    way.options.whole_if_turned = own.fit != Fit::Crop;
  }
  return way;
}

// ---- The list ----

bool Library::valid(const char *path) {
  if (!is_photo(path) && !is_pfr(path) && !is_other_picture(path))
    return false;
  for (const char *c = path; *c; c++)
    if (uint8_t(*c) < 0x20 || *c == '\\' || ((c == path || c[-1] == '/') && (*c == '.' || *c == '/')))
      return false; // hidden, above, or without a name
  return std::strlen(path) < PhotoPosition::kMostPath;
}

// The photos that could not be opened and those put together by people, in all the groups.
void Library::list_notes() {
  constexpr size_t kMostNotes = 1024;
  failure_count_ = joined_count_ = 0;
  if (!failures_.resize(kMostNotes) || !joined_.resize(kMostNotes))
    return;
  for (unsigned group = 0; group < 16; group++) {
    char inside[32], folder[kMostFullPath];
    std::snprintf(inside, sizeof(inside), "%s/%x", kCopies, group);
    if (full_path(inside, folder))
      for_each_copy(folder, [&](const char *path, uint64_t name) {
        if (ends_with(path, ".bad") && failure_count_ < kMostNotes)
          failures_[failure_count_++] = name;
        if (ends_with(path, ".own") && joined_count_ < kMostNotes && way_for(name).joined)
          joined_[joined_count_++] = name;
      });
  }
}

void Library::list_one(const char *path, const char *full, size_t bytes, int64_t changed) const {
  ListedPhoto photo = {path, bytes, changed, Status::Ok};
  const uint64_t name = hash_path(path);
  if (is_other_picture(path)) {
    photo.status = Status::UnsupportedPhoto;
  } else if (is_photo(path) && !config_.convert) {
    photo.status = Status::UnsupportedPhoto;
  } else if (is_photo(path) && bytes > config_.limits.bytes) {
    photo.status = Status::PhotoTooLarge;
  } else if (failure_count_ > 0) {
    FileReader file;
    for (size_t i = 0; i < failure_count_; i++)
      if (failures_[i] == name && file.open(full) == Status::Ok)
        known_failure(name, origin_of(file, way_for(name).options), photo.status);
  }
  PhotoOwn own;
  for (size_t i = 0; i < joined_count_; i++)
    if (joined_[i] == name && chosen_with(path, own))
      photo.with = own.with;
  listing_(listing_to_, photo);
}

bool Library::list(void *to, void (*use)(void *to, const ListedPhoto &photo)) {
  list_notes();
  listing_ = use;
  listing_to_ = to;
  const bool ok = scan({});
  listing_ = nullptr;
  return ok;
}

bool Library::size_of(const char *path, Size &size) const {
  char full[kMostFullPath];
  if (!valid(path) || !full_path(path, full))
    return false;
  if (is_pfr(path)) { // without FileReader, which reads much more than the header
    uint8_t start[kPfrV2HeaderSize];
    PfrHeader header;
    const int file = ::open(full, O_RDONLY);
    const ssize_t bytes = file < 0 ? -1 : ::read(file, start, sizeof(start));
    if (file >= 0)
      ::close(file);
    if (bytes < 0 || pfr_read_header(start, size_t(bytes), header) != Status::Ok)
      return false;
    size = header.rotation & 1 ? Size{header.height, header.width} : Size{header.width, header.height};
    return true;
  }
  FileReader file;
  PhotoInfo info;
  if (file.open(full) != Status::Ok || !read_info(file, info))
    return false;
  size = upright_size(info.stored, info.orientation);
  return true;
}

// ---- New and deleted photos ----

bool Library::erase(const char *path) const {
  char full[kMostFullPath];
  if (!valid(path) || !full_path(path, full) || (::unlink(full) != 0 && errno != ENOENT))
    return false;
  forget(hash_path(path));
  return true;
}

void Library::erase_others(const PhotoPaths &kept) {
  struct Search {
    const PhotoPaths &kept;
    char path[PhotoPosition::kMostPath];
  } other = {kept, ""};
  do { // one at a time: the folder must not change while it is being read
    *other.path = 0;
    list(&other, [](void *to, const ListedPhoto &photo) {
      Search &other = *static_cast<Search *>(to);
      if (!*other.path && std::strcmp(photo.path, other.kept.first) && std::strcmp(photo.path, other.kept.second))
        std::strcpy(other.path, photo.path);
    });
  } while (*other.path && erase(other.path));
}

// Without the extension, and without what a card does not accept in a name.
static void tidy_name(const char *name, size_t longest, char (&out)[Library::kLongestName + 1]) {
  const char *slash = std::strrchr(name, '/'), *from = slash ? slash + 1 : name, *dot = std::strrchr(from, '.');
  while (*from == '.' || *from == ' ')
    from++;
  size_t length = dot && dot > from ? size_t(dot - from) : std::strlen(from);
  if (length > longest)
    for (length = longest; (from[length] & 0xC0) == 0x80;) // not in the middle of a letter
      length--;
  while (length > 0 && (from[length - 1] == '.' || from[length - 1] == ' '))
    length--;
  for (size_t i = 0; i < length; i++)
    out[i] = uint8_t(from[i]) < 0x20 || std::strchr("\\:*?\"<>|", from[i]) ? '-' : from[i];
  out[length] = 0;
  if (!length)
    std::strcpy(out, "photo");
}

Status Library::add(const char *name, const uint8_t *data, size_t bytes, char (&path)[PhotoPosition::kMostPath]) const {
  MemoryReader file(data, bytes);
  PhotoInfo info;
  PfrHeader header;
  const char *extension = ".jpg";
  if (pfr_read_header(data, bytes, header) == Status::Ok) {
    extension = ".pfr1";
    if (!header.fits(*config_.panel))
      return Status::WrongPanel;
    if (bytes < header.file_size())
      return Status::Truncated;
  } else if (!config_.convert) {
    return Status::UnsupportedPhoto;
  } else if (!read_info(file, info)) {
    return Status::BadPhoto;
  } else if (too_large(file, info)) {
    return Status::PhotoTooLarge;
  } else if (data[0] == 0x89) {
    extension = ".png";
  }

  char tidy[kLongestName + 1], full[kMostFullPath], temporary[kMostFullPath];
  tidy_name(name, std::min(config_.longest_name, kLongestName), tidy);
  const char *folder = *config_.inside ? config_.inside : config_.new_photos;
  for (int n = 1;; n++) {
    char last[128];
    std::snprintf(last, sizeof(last), n > 1 ? "%s %d%s" : "%s%.0d%s", tidy, n > 1 ? n : 0, extension);
    *path = 0;
    if (n > 999 || !append(path, sizeof(path), folder) || !append(path, sizeof(path), last) || !full_path(path, full))
      return Status::WriteFailed;
    struct stat there;
    if (stat(full, &there) != 0)
      break;
    if (size_t(there.st_size) == bytes)
      return Status::Ok;
  }
  char inside[64];
  std::snprintf(inside, sizeof(inside), "%s/new.tmp", kCopies);
  const FilePart part = {data, bytes};
  if (!full_path(inside, temporary))
    return Status::WriteFailed;
  if (write_file(temporary, full, &part, 1))
    return Status::Ok;
  // The first time the folders are missing.
  char missing[kMostFullPath];
  if (full_path(kCopies, missing))
    mkdir(missing, 0777);
  if (full_path(folder, missing))
    mkdir(missing, 0777);
  return write_file(temporary, full, &part, 1) ? Status::Ok : Status::WriteFailed;
}

} // namespace pf
