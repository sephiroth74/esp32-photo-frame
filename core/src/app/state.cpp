#include "photoframe/state.h"
#include "photoframe/pfr.h"
#include <cstdio>
#include <cstring>

namespace pf {

// Version, 10 bytes of FlowState and SavedState, round, partner, path up to the end of the file, CRC32 of everything before it.
static constexpr uint8_t kVersion = 2;
static constexpr size_t kFixed = 23, kCrc = 4, kMost = kFixed + PhotoPosition::kMostPath + kCrc;

static void put32(uint8_t *to, uint32_t value) {
  for (int i = 0; i < 4; i++)
    to[i] = uint8_t(value >> (8 * i));
}
static uint32_t get32(const uint8_t *from) {
  return from[0] | uint32_t(from[1]) << 8 | uint32_t(from[2]) << 16 | uint32_t(from[3]) << 24;
}

bool save_state(const char *path, const SavedState &state) {
  uint8_t data[kMost];
  const FlowState &f = state.flow;
  const uint8_t fixed[] = {kVersion,           uint8_t(f.shown), uint8_t(f.problem), f.configured,          f.home_wifi, f.failures,
                           uint8_t(f.failing), f.has_photo,      f.crashes,          uint8_t(f.shown_link), state.working};
  static_assert(sizeof(fixed) + 12 == kFixed);
  std::memcpy(data, fixed, sizeof(fixed));
  put32(data + sizeof(fixed), state.position.round);
  put32(data + sizeof(fixed) + 4, uint32_t(state.position.partner));
  put32(data + sizeof(fixed) + 8, uint32_t(state.position.partner >> 32));
  const size_t length = strnlen(state.position.path, PhotoPosition::kMostPath - 1), bytes = kFixed + length;
  std::memcpy(data + kFixed, state.position.path, length);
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
  if (file.open(path) != Status::Ok || file.size() < kFixed + kCrc || file.size() >= kMost)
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
  std::memcpy(read.position.path, data + kFixed, bytes - kFixed);
  state = read;
  return true;
}

} // namespace pf
