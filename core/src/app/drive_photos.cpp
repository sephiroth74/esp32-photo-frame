#include "photoframe/drive_photos.h"
#include "app/json.h"
#include "app/names.h"
#include "photoframe/exif.h"
#include "photoframe/pfr.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace pf {

static constexpr char kDrive[] = "https://www.googleapis.com/drive/v3/files";
static constexpr char kFolderKind[] = "application/vnd.google-apps.folder";
static constexpr size_t kMostFullPath = PhotoPosition::kMostPath + 64;
static constexpr size_t kLongestPart = 50; // of a path: the memory of the frame accepts 64, with a number and the extension
static constexpr size_t kLargest = 4 * 1024 * 1024; // of a photo ready to be shown
static constexpr int kMostDepth = 8;       // folders inside folders, as in Library

// ---- The list ----

bool DriveList::write(const char *text, uint32_t &at) {
  const size_t bytes = std::strlen(text) + 1, needed = text_used_ + bytes;
  if (needed > text_.size() && !text_.extend(std::max(needed, text_.size() * 3 / 2 + 4096)))
    return false;
  std::memcpy(text_.data() + text_used_, text, bytes);
  at = uint32_t(text_used_);
  text_used_ = needed;
  return true;
}

bool DriveList::start(const char *folder, bool converts) {
  summary_ = {};
  count_ = text_used_ = 0;
  place_ = place_count_ = 0;
  converts_ = converts;
  page_.resize(0);
  Place first;
  if (!valid_drive_id(folder) || !places_.resize(kMostFolders) || !write("", first.path))
    return false;
  std::strcpy(summary_.folder, folder);
  std::strcpy(first.id, folder);
  places_[place_count_++] = first;
  return true;
}

bool DriveList::ask(Buffer<char> &address) const {
  if (!more())
    return false;
  char start[sizeof(kDrive) + 1], what[kMostDriveId + 50];
  std::snprintf(start, sizeof(start), "%s?", kDrive);
  std::snprintf(what, sizeof(what), "'%s' in parents and trashed = false", places_[place_].id);
  const FormField q = {"q", what}, size = {"pageSize", "300"}, compact = {"prettyPrint", "false"}, order = {"orderBy", "folder,modifiedTime desc"},
                  fields = {"fields", "nextPageToken,files(id,name,size,modifiedTime,mimeType,imageMediaMetadata(width,height,time))"};
  if (page_.size())
    return write_form(start, {q, size, compact, order, fields, {"pageToken", page_.data()}}, address);
  return write_form(start, {q, size, compact, order, fields}, address);
}

static bool extend_path(const char *folder, const char *name, size_t length, const char *extension, char (&path)[PhotoPosition::kMostPath]) {
  char tidy[kLongestTidyName + 1], part[kLongestTidyName + 8];
  tidy_name(name, length, kLongestPart, *extension ? "photo" : "folder", tidy);
  std::snprintf(part, sizeof(part), "%s%s", tidy, extension);
  std::strcpy(path, folder);
  return append(path, sizeof(path), part);
}

bool DriveList::add_folder(const char *id, const char *name) {
  const Place &above = places_[place_];
  char path[PhotoPosition::kMostPath];
  if (place_count_ == kMostFolders || above.depth == kMostDepth || !extend_path(text(above.path), name, std::strlen(name), "", path))
    return true; // what is in there is left out
  Place place;
  std::strcpy(place.id, id);
  place.depth = above.depth + 1;
  if (!write(path, place.path))
    return false;
  places_[place_count_++] = place;
  return true;
}

static DrivePhoto::Kind kind_of(const char *name, const char *kind, bool &photo) {
  using Kind = DrivePhoto::Kind;
  photo = true;
  if (is_pfr(name))
    return Kind::Prepared;
  if (!std::strcmp(kind, "image/jpeg"))
    return Kind::Readable;
  if (!std::strcmp(kind, "image/png"))
    return Kind::Png;
  photo = !std::strncmp(kind, "image/", 6) && std::strcmp(kind, "image/svg+xml");
  return Kind::Other;
}

bool DriveList::add_photo(const char *id, const char *name, const char *kind, Record &record) {
  bool photo;
  record.kind = kind_of(name, kind, photo);
  const bool prepared = record.kind == DrivePhoto::Kind::Prepared;
  if (!photo || (!prepared && !converts_) || count_ == kMostPhotos)
    return true;
  char path[PhotoPosition::kMostPath]; // whatever it is, what arrives is a JPEG
  if (!extend_path(text(places_[place_].path), name, stem_length(name), prepared ? ".pfr1" : ".jpg", path))
    return true;
  if (!write(path, record.path) || !write(id, record.id) ||
      (count_ == records_.size() && !records_.extend(std::min(records_.size() * 2 + 256, kMostPhotos))))
    return false;
  records_[count_++] = record;
  return true;
}

// "2019:08:14 12:30:11"
static Date read_date(const char *text) {
  Date date;
  if (std::sscanf(text, "%4d:%2d:%2d", &date.year, &date.month, &date.day) != 3 || date.year < 1800 || date.month < 1 || date.month > 12 ||
      date.day < 1 || date.day > 31)
    return {};
  return date;
}

bool DriveList::read(const char *answer, size_t length) {
  JsonMemory memory;
  JsonDocument read(&memory);
  if (!more() || deserializeJson(read, answer, length) || !read["files"].is<JsonArrayConst>())
    return false;
  for (const JsonVariantConst file : read["files"].as<JsonArrayConst>()) {
    const char *id = file["id"] | "", *name = file["name"] | "", *kind = file["mimeType"] | "";
    if (!valid_drive_id(id))
      continue;
    if (!std::strcmp(kind, kFolderKind)) {
      if (!add_folder(id, name))
        return false;
      continue;
    }
    const char *size = file["size"] | "", *modified = file["modifiedTime"] | "";
    const JsonVariantConst picture = file["imageMediaMetadata"];
    const Date taken = read_date(picture["time"] | "");
    Record record;
    for (const char *part : {id, modified, size})
      record.stamp = crc32(reinterpret_cast<const uint8_t *>(part), std::strlen(part) + 1, record.stamp);
    record.bytes = uint32_t(std::min(std::strtoull(size, nullptr, 10), 0xFFFFFFFFull));
    record.width = uint16_t(std::clamp(picture["width"] | 0, 0, 0xFFFF));
    record.height = uint16_t(std::clamp(picture["height"] | 0, 0, 0xFFFF));
    record.year = uint16_t(taken.year), record.month = uint8_t(taken.month), record.day = uint8_t(taken.day);
    if (!add_photo(id, name, kind, record))
      return false;
  }
  const char *next = read["nextPageToken"] | "";
  if (!page_.resize(*next ? std::strlen(next) + 1 : 0))
    return false;
  if (*next)
    std::strcpy(page_.data(), next);
  else
    place_++;
  return true;
}

// A card makes no difference between capital and small letters.
static int compare_loosely(const char *a, const char *b) {
  while (*a && lower(*a) == lower(*b))
    a++, b++;
  return uint8_t(lower(*a)) - uint8_t(lower(*b));
}

// In a Drive more photos can have the same name, and IMG_1.HEIC and IMG_1.JPG would become the same file. Always in the same way,
// or they would be downloaded again.
bool DriveList::separate_names() {
  Buffer<uint16_t> order;
  if (!order.resize(count_))
    return false;
  for (int again = 0; again < 5; again++) {
    for (size_t i = 0; i < count_; i++)
      order[i] = uint16_t(i);
    std::sort(order.data(), order.data() + count_, [&](uint16_t a, uint16_t b) {
      const int names = compare_loosely(text(records_[a].path), text(records_[b].path));
      return names ? names < 0 : std::strcmp(text(records_[a].id), text(records_[b].id)) < 0;
    });
    bool changed = false;
    for (size_t i = 0, first = 0; i < count_; i++) {
      const char *path = text(records_[order[i]].path);
      if (i == first || compare_loosely(path, text(records_[order[first]].path))) {
        first = i;
        continue;
      }
      const char *dot = std::strrchr(path, '.');
      char other[PhotoPosition::kMostPath + 16];
      std::snprintf(other, sizeof(other), "%.*s %d%s", int(dot - path), path, int(i - first + 1), dot);
      uint32_t at;
      if (std::strlen(other) >= PhotoPosition::kMostPath)
        continue;
      if (!write(other, at))
        return false;
      records_[order[i]].path = at;
      changed = true;
    }
    if (!changed)
      break;
  }
  return true;
}

bool DriveList::finish(int64_t now) {
  if (more() || !separate_names())
    return false;
  for (size_t i = 0; i < count_; i++)
    records_[i].name = hash_path(text(records_[i].path));
  std::sort(records_.data(), records_.data() + count_, [](const Record &a, const Record &b) { return a.name < b.name; });
  summary_.photos = uint32_t(count_);
  summary_.checked = now;
  places_.resize(0);
  place_ = place_count_ = 0;
  return true;
}

void DriveList::swap(DriveList &other) {
  std::swap(summary_, other.summary_);
  records_.swap(other.records_);
  text_.swap(other.text_);
  page_.swap(other.page_);
  places_.swap(other.places_);
  std::swap(count_, other.count_);
  std::swap(text_used_, other.text_used_);
  std::swap(place_, other.place_);
  std::swap(place_count_, other.place_count_);
  std::swap(converts_, other.converts_);
}

// ---- Its file ----

// Then the records and the texts, as they are in memory: only the frame that wrote it reads it.
struct ListHeader {
  uint32_t magic = 0, version = 0;
  DriveList::Summary summary;
  uint32_t text = 0, content = 0; // bytes, CRC32 of what follows
};
static constexpr uint32_t kListMagic = 0x4C444650, kListVersion = 1; // "PFDL"

static bool read_header(FileReader &file, const char *path, ListHeader &header) {
  return file.open(path) == Status::Ok && file.read(reinterpret_cast<uint8_t *>(&header), sizeof(header)) == sizeof(header) &&
         header.magic == kListMagic && header.version == kListVersion && header.summary.photos <= DriveList::kMostPhotos &&
         header.summary.folder[kMostDriveId - 1] == 0;
}

bool DriveList::peek(const char *path, Summary &summary) {
  FileReader file;
  ListHeader header;
  const bool ok = read_header(file, path, header);
  if (ok)
    summary = header.summary;
  return ok;
}

bool DriveList::load(const char *path) {
  FileReader file;
  ListHeader header;
  DriveList read;
  if (!read_header(file, path, header))
    return false;
  const size_t count = header.summary.photos, bytes = count * sizeof(Record);
  if (file.size() != sizeof(header) + bytes + header.text || !read.records_.resize(count) || !read.text_.resize(header.text))
    return false;
  uint8_t *const records = reinterpret_cast<uint8_t *>(read.records_.data()), *const text = reinterpret_cast<uint8_t *>(read.text_.data());
  if (file.read(records, bytes) != bytes || file.read(text, header.text) != header.text ||
      crc32(text, header.text, crc32(records, bytes)) != header.content)
    return false;
  read.summary_ = header.summary;
  read.count_ = count;
  read.text_used_ = header.text;
  swap(read);
  return true;
}

bool DriveList::save(const char *temporary, const char *path) const {
  const uint8_t *const records = reinterpret_cast<const uint8_t *>(records_.data()), *const text = reinterpret_cast<const uint8_t *>(text_.data());
  const size_t bytes = count_ * sizeof(Record);
  ListHeader header;
  header.magic = kListMagic, header.version = kListVersion;
  header.summary = summary_;
  header.text = uint32_t(text_used_);
  header.content = crc32(text, text_used_, crc32(records, bytes));
  const FilePart parts[] = {{reinterpret_cast<const uint8_t *>(&header), sizeof(header)}, {records, bytes}, {text, text_used_}};
  return write_file(temporary, path, parts, 3);
}

// ---- Its photos ----

DrivePhoto DriveList::operator[](size_t i) const {
  const Record &r = records_[i];
  return {text(r.path), text(r.id), r.kind, {r.width, r.height}, r.bytes, {r.year, r.month, r.day, 0}, r.unavailable};
}

int DriveList::find(const char *path) const {
  const uint64_t name = hash_path(path);
  const Record *const end = records_.data() + count_;
  const Record *const found = std::lower_bound(records_.data(), end, name, [](const Record &record, uint64_t name) { return record.name < name; });
  return found != end && found->name == name ? int(found - records_.data()) : -1;
}

int DriveList::next_ones(const PhotoPosition &position, PhotoOrder order, uint16_t *which, int most) const {
  Buffer<uint64_t> keys;
  if (most <= 0 || !keys.resize(size_t(most)))
    return 0;
  int found = 0;
  for (int pass = 0; pass < 2 && found < most; pass++) {
    const int first = found;
    const uint32_t round = position.round + uint32_t(pass);
    const uint64_t reached = turn_key(order, round, position.path);
    for (size_t i = 0; i < count_; i++) {
      const char *path = text(records_[i].path);
      const uint64_t key = turn_key(order, round, path);
      if ((pass == 0 && *position.path && !turn_before(reached, position.path, key, path)) ||
          (pass == 1 && std::find(which, which + first, uint16_t(i)) != which + first))
        continue;
      int at = found;
      while (at > first && turn_before(key, path, keys[at - 1], text(records_[which[at - 1]].path)))
        at--;
      if (at == most)
        continue;
      found += found < most;
      for (int j = found - 1; j > at; j--)
        which[j] = which[j - 1], keys[j] = keys[j - 1];
      which[at] = uint16_t(i), keys[at] = key;
    }
  }
  return found;
}

// ---- Downloaded photos ----

static bool join(const char *folder, const char *name, char (&out)[kMostFullPath]) {
  *out = 0;
  return append(out, sizeof(out), folder) && append(out, sizeof(out), name);
}

static Library library_of(const char *folder, const Panel *panel) {
  Library::Config config;
  config.folder = folder;
  config.panel = panel;
  return Library(config);
}

bool DrivePhotos::read_list(const char *folder) {
  char path[kMostFullPath];
  if (!std::exchange(loaded_, true) && join(folder, kList, path))
    list_.load(path);
  return loaded_;
}

bool DrivePhotos::listed() const { return *config_.folder && !std::strcmp(list_.summary().folder, config_.folder); }

bool DrivePhotos::is_there(const char *folder, const char *path) const {
  char full[kMostFullPath];
  struct stat info;
  return join(folder, path, full) && stat(full, &info) == 0;
}

void DrivePhotos::find_missing(const char *folder, const Turn &turn, int ahead, Wanted &wanted) {
  uint16_t next[kMostAhead];
  const int count = list_.next_ones(turn.position, config_.order, next, std::min(ahead, kMostAhead));
  for (int i = 0; i < count; i++) {
    const DrivePhoto photo = list_[next[i]];
    if (!photo.unavailable && !is_there(folder, photo.path))
      wanted.which[wanted.count++] = next[i];
  }
}

bool DrivePhotos::look(const Turn &turn, int ahead, Stock &stock, bool count) {
  const char *folder = host_.open();
  if (!folder)
    return false;
  read_list(folder);
  stock.list = list_.summary();
  stock.listed = listed();
  Wanted wanted;
  if (stock.listed)
    find_missing(folder, turn, ahead, wanted);
  stock.missing = wanted.count;
  if (count) {
    stock.ready = 0;
    library_of(folder, config_.panel).list(&stock.ready, [](void *to, const ListedPhoto &) { ++*static_cast<int *>(to); });
  }
  host_.close();
  return true;
}

// ---- A new list ----

static constexpr size_t kLongest = 512 * 1024; // an answer with 300 files is about 100 KB

DriveAnswer DrivePhotos::ask_list(int64_t now) {
  DriveList list;
  Buffer<char> address;
  Buffer<uint8_t> answer;
  size_t length = 0;
  if (!list.start(config_.folder, config_.converts))
    return DriveAnswer::Missing;
  while (list.more()) {
    if (!list.ask(address))
      return DriveAnswer::Unreachable;
    const DriveAnswer result = host_.get(address.data(), true, kLongest, answer, length);
    if (result != DriveAnswer::Ok)
      return result;
    if (!list.read(reinterpret_cast<const char *>(answer.data()), length))
      return DriveAnswer::Unreachable;
    if (!host_.go_on())
      return DriveAnswer::Ok; // the list stays the one before
  }
  return list.finish(now) && use_list(list) ? DriveAnswer::Ok : DriveAnswer::Unreachable;
}

// Without the empty folders that are left.
static void erase_empty_folders(char (&path)[kMostFullPath], int depth) {
  DIR *folder = opendir(path);
  if (!folder)
    return;
  const size_t length = std::strlen(path);
  Buffer<FolderName> inside;
  size_t count = 0;
  while (const dirent *entry = readdir(folder)) {
    struct stat info;
    if (*entry->d_name == '.' || std::strlen(entry->d_name) >= sizeof(FolderName) || !append(path, sizeof(path), entry->d_name))
      continue;
    if (stat(path, &info) == 0 && S_ISDIR(info.st_mode) && (count < inside.size() || inside.extend(count * 2 + 16)))
      std::strcpy(inside[count++].path, entry->d_name);
    path[length] = 0;
  }
  closedir(folder);
  for (size_t i = 0; i < count; i++) { // a folder must not change while it is being read
    append(path, sizeof(path), inside[i].path);
    if (depth < kMostDepth)
      erase_empty_folders(path, depth + 1);
    ::rmdir(path);
    path[length] = 0;
  }
}

// Photos that are no longer in the Drive, or that have changed: these are downloaded again when it is their turn.
void DrivePhotos::delete_old(const char *folder, const DriveList &list) {
  constexpr int kAtOnce = 32;
  struct Old {
    const DriveList &before, &now;
    Buffer<PhotoPaths> paths; // only the first of each one
    int count = 0;
  } old = {list_, list, {}, 0};
  if (!old.paths.resize(kAtOnce))
    return;
  Library library = library_of(folder, config_.panel);
  bool any = false;
  do {
    old.count = 0;
    library.list(&old, [](void *to, const ListedPhoto &photo) {
      Old &old = *static_cast<Old *>(to);
      const int now = old.now.find(photo.path), before = old.before.find(photo.path);
      if (old.count < kAtOnce && (now < 0 || (before >= 0 && !old.now.same(size_t(now), old.before, size_t(before)))))
        std::strcpy(old.paths[old.count++].first, photo.path);
    });
    for (int i = 0; i < old.count; i++) {
      if (!library.erase(old.paths[i].first))
        return;
      any = true;
    }
  } while (old.count == kAtOnce);
  char path[kMostFullPath];
  if (any && std::snprintf(path, sizeof(path), "%s", folder) < int(sizeof(path)))
    erase_empty_folders(path, 0);
}

bool DrivePhotos::use_list(DriveList &list) {
  const char *folder = host_.open();
  if (!folder)
    return false;
  delete_old(folder, list); // first: if the power goes out, the list before still knows which ones are old
  char temporary[kMostFullPath], path[kMostFullPath];
  const bool ok = join(folder, ".list.tmp", temporary) && join(folder, kList, path) && list.save(temporary, path);
  host_.close();
  list_.swap(list);
  return ok;
}

// ---- New photos ----

bool DrivePhotos::opens(const DrivePhoto &photo) const {
  return (photo.kind == DrivePhoto::Kind::Prepared && photo.bytes <= kLargest) ||
         ((photo.kind == DrivePhoto::Kind::Readable || photo.kind == DrivePhoto::Kind::Png) &&
          photo.bytes <= std::min(config_.limits.bytes, kLargest) && int64_t(photo.size.w) * photo.size.h <= config_.limits.pixels);
}

// Without asking Google for a smaller copy. Drawings and logos are small PNG files; the large ones are photos.
bool DrivePhotos::better_whole(const DrivePhoto &photo) const {
  constexpr uint32_t kSmall = 500000;
  return photo.kind == DrivePhoto::Kind::Prepared || (photo.kind == DrivePhoto::Kind::Png && photo.bytes <= kSmall && opens(photo));
}

// How long the long side has to be, for the short one to be enough whichever way the frame hangs.
static int side_for(const DrivePhoto &photo, const Panel &panel) {
  const int enough = std::max(panel.width, panel.height), w = photo.size.w, h = photo.size.h;
  if (!w || !h)
    return 2 * enough;
  const int longest = std::max(w, h), shortest = std::min(w, h);
  return int(std::min<int64_t>((int64_t(enough) * longest + shortest - 1) / shortest, longest));
}

// Google makes smaller JPEG copies, already upright, of any picture. The address arrives with a small size at the end, and
// another one can be asked for: this is not documented, so the frame can also do without.
DriveAnswer DrivePhotos::ask_link(const DrivePhoto &photo, Buffer<char> &link) {
  static constexpr char kStart[] = "https://", kGoogle[] = ".googleusercontent.com/";
  char address[sizeof(kDrive) + kMostDriveId + 40];
  std::snprintf(address, sizeof(address), "%s/%s?fields=thumbnailLink", kDrive, photo.id);
  Buffer<uint8_t> answer;
  size_t length = 0;
  const DriveAnswer result = host_.get(address, true, 16 * 1024, answer, length);
  if (result != DriveAnswer::Ok)
    return result;
  JsonMemory memory;
  JsonDocument read(&memory);
  const char *found = deserializeJson(read, reinterpret_cast<const char *>(answer.data()), length) ? "" : read["thumbnailLink"] | "";
  const char *host = std::strstr(found, kGoogle), *size = std::strrchr(found, '=');
  const size_t start = sizeof(kStart) - 1;
  if (std::strncmp(found, kStart, start) || !host || std::strcspn(found + start, "/@?#") != size_t(host - found) - start + sizeof(kGoogle) - 2 ||
      !size || size[1] != 's')
    return DriveAnswer::Ok; // there is none
  const size_t kept = size_t(size - found);
  if (!link.resize(kept + 16))
    return DriveAnswer::Unreachable;
  std::memcpy(link.data(), found, kept);
  std::snprintf(link.data() + kept, 16, "=s%d-rj", side_for(photo, *config_.panel));
  return DriveAnswer::Ok;
}

static bool is_jpeg(const Buffer<uint8_t> &data, size_t length) { return length > 4 && data[0] == 0xFF && data[1] == 0xD8; }

DriveAnswer DrivePhotos::download_link(const Buffer<char> &link, Buffer<uint8_t> &data, size_t &length) {
  const DriveAnswer result = host_.get(link.data(), false, std::min(config_.limits.bytes, kLargest), data, length);
  return result == DriveAnswer::Ok && !is_jpeg(data, length) ? DriveAnswer::Refused : result;
}

DriveAnswer DrivePhotos::download_original(const DrivePhoto &photo, Buffer<uint8_t> &data, size_t &length) {
  char address[sizeof(kDrive) + kMostDriveId + 20];
  std::snprintf(address, sizeof(address), "%s/%s?alt=media", kDrive, photo.id);
  return host_.get(address, true, photo.bytes, data, length);
}

// Makes room for a photo by deleting those whose turn is the farthest away, unless the new one comes even later.
bool DrivePhotos::make_room(const char *folder, const Turn &turn, size_t which, size_t bytes) {
  if (!std::exchange(room_known_, true))
    room_ = host_.room();
  struct Far {
    const Turn &turn;
    PhotoOrder order;
    PhotoPaths path; // only the first one
    size_t bytes = 0;

    // Comes after the other one.
    bool beyond(const char *a, const char *b) const {
      const PhotoPosition &p = turn.position;
      const auto late = [&](const char *path) { // not in this round
        return *p.path && !turn_before(turn_key(order, p.round, p.path), p.path, turn_key(order, p.round, path), path);
      };
      const bool late_a = late(a), late_b = late(b);
      if (late_a != late_b)
        return late_a;
      const uint32_t round = p.round + late_a;
      return turn_before(turn_key(order, round, b), b, turn_key(order, round, a), a);
    }
  };
  const char *path = list_[which].path;
  Library library = library_of(folder, config_.panel);
  for (int deleted = 0; room_ < bytes && deleted < 64; deleted++) {
    Far far = {turn, config_.order, {}, 0};
    library.list(&far, [](void *to, const ListedPhoto &photo) {
      Far &far = *static_cast<Far *>(to);
      const PhotoPaths &shown = far.turn.shown;
      if (std::strcmp(photo.path, shown.first) && std::strcmp(photo.path, shown.second) && (!*far.path.first || far.beyond(photo.path, far.path.first)))
        std::strcpy(far.path.first, photo.path), far.bytes = photo.bytes;
    });
    if (!*far.path.first || !far.beyond(far.path.first, path) || !library.erase(far.path.first))
      return false;
    room_ += far.bytes;
  }
  return room_ >= bytes;
}

// Otherwise they would be downloaded for nothing, every time.
void DrivePhotos::leave_out_what_does_not_fit(const char *folder, const Turn &turn, Wanted &wanted) {
  size_t bytes = 0;
  for (int i = 0; i < wanted.count; i++) {
    const DrivePhoto photo = list_[wanted.which[i]];
    bytes += photo.kind == DrivePhoto::Kind::Prepared ? photo.bytes : std::min(size_t(photo.bytes), config_.usual);
    if (!make_room(folder, turn, wanted.which[i], bytes))
      wanted.count = i;
  }
}

bool DrivePhotos::keep(const Turn &turn, size_t which, const Buffer<uint8_t> &data, size_t length) {
  const DrivePhoto photo = list_[which];
  uint8_t block[kExifDateBytes];
  FilePart parts[] = {{data.data(), length}, {block, 0}, {data.data(), 0}};
  MemoryReader reader(data.data(), length);
  PhotoInfo info;
  if (photo.kind != DrivePhoto::Kind::Prepared && photo.taken.year && is_jpeg(data, length) && read_info(reader, info) && !info.taken.year &&
      info.orientation == 1) {
    write_exif_date(photo.taken, block);
    parts[0].bytes = 2, parts[1].bytes = sizeof(block), parts[2] = {data.data() + 2, length - 2};
  }
  const size_t bytes = length + parts[1].bytes;
  const char *folder = host_.open();
  if (!folder)
    return false;
  char temporary[kMostFullPath], path[kMostFullPath];
  bool ok = make_room(folder, turn, which, bytes) && join(folder, ".new.tmp", temporary) && join(folder, photo.path, path);
  if (ok) {
    for (char *slash = path + std::strlen(folder) + 1; (slash = std::strchr(slash, '/')); *slash++ = '/') {
      *slash = 0;
      mkdir(path, 0777);
    }
    ok = write_file(temporary, path, parts, 3);
    room_ -= ok ? bytes : 0;
  }
  host_.close();
  return ok;
}

DrivePhotos::Outcome DrivePhotos::fetch(const Turn &turn, int ahead, bool again, int64_t now) {
  Outcome outcome;
  const char *folder = host_.open();
  if (!folder)
    return outcome;
  read_list(folder);
  host_.close();
  room_known_ = false;
  if (again || !listed())
    outcome.answer = ask_list(now);
  if (outcome.answer != DriveAnswer::Ok || !listed() || !(folder = host_.open()))
    return outcome;
  Wanted wanted;
  find_missing(folder, turn, ahead, wanted);
  leave_out_what_does_not_fit(folder, turn, wanted);
  host_.close();

  // First everything that the Drive has to answer, then the pictures, which come from another computer of Google: opening a secure
  // connection takes more than one second.
  Buffer<char> links[kMostAhead];
  Buffer<uint8_t> data;
  size_t length = 0;
  bool given_up = false, full = false;
  const auto finished = [&](size_t which, DriveAnswer answer) { // false = it is useless to go on
    if (answer == DriveAnswer::Ok) {
      full = !keep(turn, which, data, length);
      outcome.downloaded += !full;
      return !full && host_.go_on();
    }
    if (answer == DriveAnswer::Missing || answer == DriveAnswer::Refused) { // only this one
      list_.give_up(which);
      return given_up = true;
    }
    outcome.answer = answer;
    return false;
  };
  bool going = true;
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < wanted.count && going; i++) {
      const size_t which = wanted.which[i];
      const DrivePhoto photo = list_[which];
      if (pass == 1 && !links[i].size())
        continue;
      DriveAnswer answer = DriveAnswer::Refused;
      if (pass == 1)
        answer = download_link(links[i], data, length);
      else if (!better_whole(photo))
        answer = ask_link(photo, links[i]);
      if (pass == 0 && answer == DriveAnswer::Ok && links[i].size()) {
        going = host_.go_on();
        continue;
      }
      if (answer == DriveAnswer::Refused || (pass == 1 && answer == DriveAnswer::Missing) || (pass == 0 && answer == DriveAnswer::Ok))
        answer = opens(photo) ? download_original(photo, data, length) : DriveAnswer::Refused;
      going = finished(which, answer);
    }
  }
  outcome.complete = going;
  if (given_up && (folder = host_.open())) {
    char temporary[kMostFullPath], path[kMostFullPath];
    if (join(folder, ".list.tmp", temporary) && join(folder, kList, path))
      list_.save(temporary, path);
    host_.close();
  }
  return outcome;
}

// ---- Files ----

static bool erase_inside(char (&path)[kMostFullPath], int depth) {
  const size_t length = std::strlen(path);
  for (bool again = true; again;) { // some at a time: a folder must not change while it is being read
    DIR *folder = opendir(path);
    if (!folder)
      return ::unlink(path) == 0;
    Buffer<char> names;
    size_t used = 0;
    constexpr size_t kAtOnce = 8 * 1024;
    again = false;
    if (!names.resize(kAtOnce)) {
      closedir(folder);
      return false;
    }
    while (const dirent *entry = readdir(folder)) {
      const size_t bytes = std::strlen(entry->d_name) + 1;
      if (!std::strcmp(entry->d_name, ".") || !std::strcmp(entry->d_name, ".."))
        continue;
      if (used + bytes > kAtOnce) {
        again = true;
        break;
      }
      std::memcpy(names.data() + used, entry->d_name, bytes);
      used += bytes;
    }
    closedir(folder);
    for (size_t at = 0; at < used; at += std::strlen(names.data() + at) + 1) {
      const bool ok = depth < 12 && append(path, sizeof(path), names.data() + at) && erase_inside(path, depth + 1);
      path[length] = 0;
      if (!ok)
        return false;
    }
  }
  return ::rmdir(path) == 0;
}

bool erase_folder(const char *path) {
  char full[kMostFullPath];
  struct stat info;
  if (std::snprintf(full, sizeof(full), "%s", path) >= int(sizeof(full)))
    return false;
  return stat(full, &info) != 0 || erase_inside(full, 0);
}

void write_exif_date(const Date &date, uint8_t (&block)[kExifDateBytes]) {
  static constexpr uint8_t kStart[] = {
      0xFF, 0xE1, 0, kExifDateBytes - 2, 'E', 'x', 'i', 'f', 0, 0, // the length is without the marker
      'I',  'I',  42, 0, 8, 0, 0, 0,                               // positions are counted from here
      1,    0,    0x69, 0x87, 4, 0, 1, 0, 0, 0, 26, 0, 0, 0, 0, 0, 0, 0,  // one entry: where the others are
      1,    0,    0x03, 0x90, 2, 0, 20, 0, 0, 0, 44, 0, 0, 0, 0, 0, 0, 0, // the date taken: 20 characters
  };
  static_assert(sizeof(kStart) + 20 == kExifDateBytes);
  std::memcpy(block, kStart, sizeof(kStart));
  char text[40];
  std::snprintf(text, sizeof(text), "%04d:%02d:%02d 00:00:00", date.year % 10000, date.month % 100, date.day % 100);
  std::memcpy(block + sizeof(kStart), text, 20);
}

} // namespace pf
