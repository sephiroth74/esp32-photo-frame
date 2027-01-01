#include "photoframe/state.h"
#include "photoframe/pfr.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace pf {

// Version, 10 bytes of FlowState and SavedState, round, partner, code, address, two labels, path up to the end of the file, CRC32 of
// everything before it. A label: year, month, day, length of the name, name.
static constexpr uint8_t kVersion = 4;
static constexpr size_t kFixed = 33, kCode = 23, kLabel = 5, kCrc = 4;
static constexpr size_t kLeast = kFixed + 2 * kLabel + kCrc;
static constexpr size_t kMost = kLeast + 2 * PhotoLabel::kMostName + PhotoPosition::kMostPath;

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
  to[4] = uint8_t(length);
  std::memcpy(to + kLabel, label.name, length);
  return kLabel + length;
}

// The bytes used, or 0 if they are not enough.
static size_t read_label(const uint8_t *from, size_t bytes, PhotoLabel &label) {
  if (bytes < kLabel || from[4] >= PhotoLabel::kMostName || bytes < kLabel + from[4])
    return 0;
  label.taken = {from[0] | from[1] << 8, from[2], from[3], 0};
  std::memcpy(label.name, from + kLabel, from[4]);
  return kLabel + from[4];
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
  const size_t length = strnlen(state.position.path, PhotoPosition::kMostPath - 1);
  std::memcpy(data + bytes, state.position.path, length);
  bytes += length;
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
  if (file.read(data, file.size()) != file.size() || data[0] != kVersion || crc32(data, bytes) != get32(data + bytes))
    return false;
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
    const size_t used = read_label(data + at, bytes - at, *label);
    if (!used)
      return false;
    at += used;
  }
  if (bytes - at >= PhotoPosition::kMostPath)
    return false;
  std::memcpy(read.position.path, data + at, bytes - at);
  state = read;
  return true;
}

} // namespace pf
