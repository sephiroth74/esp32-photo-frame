#include "photoframe/state.h"
#include "photoframe/pfr.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace pf {

// Version, 10 bytes of FlowState and SavedState, round, partner, code, address, two labels, path of the position, paths of the
// photos on the display, what is left to the next photo, CRC32 of everything before it. A label: year, month, day, what is already drawn, length of the name,
// name. A path: two bytes of length, path.
//
// Version 5 ended with the paths. Version 4 had no drawn in the labels, and ended with the path of the position, without its
// length. Losing the state would mean going back to the first setup.
static constexpr uint8_t kVersion = 6, kOldVersion = 5, kOldestVersion = 4;
static constexpr size_t kFixed = 33, kCode = 23, kLabel = 6, kLeft = 4, kCrc = 4;
static constexpr size_t kLeast = kFixed + 2 * (kLabel - 1) + kCrc;
static constexpr size_t kMost = kFixed + 2 * (kLabel + PhotoLabel::kMostName) + 3 * (2 + PhotoPosition::kMostPath) + kLeft + kCrc;

static void put32(uint8_t *to, uint32_t value) {
  for (int i = 0; i < 4; i++)
    to[i] = uint8_t(value >> (8 * i));
}
static uint32_t get32(const uint8_t *from) {
  return from[0] | uint32_t(from[1]) << 8 | uint32_t(from[2]) << 16 | uint32_t(from[3]) << 24;
}

static size_t write_label(uint8_t *to, const PhotoLabel &label) {
  const size_t length = strnlen(label.name, PhotoLabel::kMostName - 1);
  to[0] = uint8_t(label.taken.year);
  to[1] = uint8_t(label.taken.year >> 8);
  to[2] = uint8_t(label.taken.month);
  to[3] = uint8_t(label.taken.day);
  to[4] = label.drawn;
  to[5] = uint8_t(length);
  std::memcpy(to + kLabel, label.name, length);
  return kLabel + length;
}

// The bytes used, or 0 if they are not enough.
static size_t read_label(const uint8_t *from, size_t bytes, bool old, PhotoLabel &label) {
  const size_t start = old ? kLabel - 1 : kLabel;
  if (bytes < start || from[start - 1] >= PhotoLabel::kMostName || bytes < start + from[start - 1])
    return 0;
  label.taken = {from[0] | from[1] << 8, from[2], from[3], 0};
  label.drawn = old ? 0 : from[4];
  std::memcpy(label.name, from + start, from[start - 1]);
  return start + from[start - 1];
}

static size_t write_path(uint8_t *to, const char *path) {
  const size_t length = strnlen(path, PhotoPosition::kMostPath - 1);
  to[0] = uint8_t(length);
  to[1] = uint8_t(length >> 8);
  std::memcpy(to + 2, path, length);
  return 2 + length;
}

static size_t read_path(const uint8_t *from, size_t bytes, char (&path)[PhotoPosition::kMostPath]) {
  const size_t length = bytes < 2 ? sizeof(path) : size_t(from[0] | from[1] << 8);
  if (length >= sizeof(path) || bytes < 2 + length)
    return 0;
  std::memcpy(path, from + 2, length);
  return 2 + length;
}

bool save_state(const char *path, const SavedState &state) {
  uint8_t data[kMost];
  const FlowState &f = state.flow;
  const uint8_t fixed[] = {kVersion,           uint8_t(f.shown), uint8_t(f.problem), f.configured,          f.home_wifi, f.failures,
                           uint8_t(f.failing), f.has_photo,      f.crashes,          uint8_t(f.shown_link), state.working};
  static_assert(sizeof(fixed) + 12 == kCode && kCode + sizeof(state.code) - 1 + 4 == kFixed);
  std::memcpy(data, fixed, sizeof(fixed));
  put32(data + sizeof(fixed), state.position.round);
  put32(data + sizeof(fixed) + 4, uint32_t(state.position.partner));
  put32(data + sizeof(fixed) + 8, uint32_t(state.position.partner >> 32));
  std::memset(data + kCode, 0, sizeof(state.code) - 1);
  std::memcpy(data + kCode, state.code, strnlen(state.code, sizeof(state.code) - 1));
  put32(data + kFixed - 4, state.address);
  size_t bytes = kFixed;
  bytes += write_label(data + bytes, state.labels.first);
  bytes += write_label(data + bytes, state.labels.second);
  for (const char *one : {state.position.path, state.shown.first, state.shown.second})
    bytes += write_path(data + bytes, one);
  put32(data + bytes, f.photo_left);
  bytes += kLeft;
  put32(data + bytes, crc32(data, bytes));
  char temporary[200];
  if (std::snprintf(temporary, sizeof(temporary), "%s.tmp", path) >= int(sizeof(temporary)))
    return false;
  const FilePart part = {data, bytes + kCrc};
  return write_file(temporary, path, &part, 1);
}

bool load_state(const char *path, SavedState &state) {
  uint8_t data[kMost];
  FileReader file;
  if (file.open(path) != Status::Ok || file.size() < kLeast || file.size() >= kMost)
    return false;
  const size_t bytes = file.size() - kCrc;
  if (file.read(data, file.size()) != file.size() || data[0] < kOldestVersion || data[0] > kVersion || crc32(data, bytes) != get32(data + bytes))
    return false;
  const bool old = data[0] == kOldestVersion;
  if (data[1] > uint8_t(Screen::ConfirmReset) || data[2] > uint8_t(Problem::Internal) || data[6] > uint8_t(Problem::Internal) ||
      data[9] > uint8_t(Link::HotspotHomeLost))
    return false;
  SavedState read;
  read.flow.shown = Screen(data[1]);
  read.flow.problem = Problem(data[2]);
  read.flow.configured = data[3] != 0;
  read.flow.home_wifi = data[4] != 0;
  read.flow.failures = data[5];
  read.flow.failing = Problem(data[6]);
  read.flow.has_photo = data[7] != 0;
  read.flow.crashes = data[8];
  read.flow.shown_link = Link(data[9]);
  read.working = data[10] != 0;
  read.position.round = get32(data + 11);
  read.position.partner = get32(data + 15) | uint64_t(get32(data + 19)) << 32;
  std::memcpy(read.code, data + kCode, sizeof(read.code) - 1);
  read.address = get32(data + kFixed - 4);
  size_t at = kFixed;
  for (PhotoLabel *label : {&read.labels.first, &read.labels.second}) {
    const size_t used = read_label(data + at, bytes - at, old, *label);
    if (!used)
      return false;
    at += used;
  }
  if (old) {
    if (bytes - at >= PhotoPosition::kMostPath)
      return false;
    std::memcpy(read.position.path, data + at, bytes - at);
    std::strcpy(read.shown.first, read.position.path);
  } else {
    for (char (*path)[PhotoPosition::kMostPath] : {&read.position.path, &read.shown.first, &read.shown.second}) {
      const size_t used = read_path(data + at, bytes - at, *path);
      if (!used)
        return false;
      at += used;
    }
    if (data[0] > kOldVersion && bytes - at == kLeft) {
      read.flow.photo_left = get32(data + at);
      at += kLeft;
    }
    if (at != bytes)
      return false;
  }
  state = read;
  return true;
}

} // namespace pf
