#include "photoframe/base.h"
#include <atomic>
#include <cstdlib>

namespace pf {

static AllocFn g_alloc = nullptr;
static FreeFn g_free = nullptr;
static std::atomic<size_t> g_in_use{0}, g_peak{0}; // a computer converts several photos at once

// The size is stored in front of the block; 16 bytes keep the alignment.
static constexpr size_t kPrefix = 16;

void set_allocator(AllocFn alloc, FreeFn free) {
  g_alloc = alloc;
  g_free = free;
}

void *allocate(size_t bytes) {
  if (bytes > SIZE_MAX - kPrefix)
    return nullptr;
  auto *block = static_cast<uint8_t *>(g_alloc ? g_alloc(bytes + kPrefix) : std::malloc(bytes + kPrefix));
  if (!block)
    return nullptr;
  *reinterpret_cast<size_t *>(block) = bytes;
  const size_t now = g_in_use += bytes;
  size_t peak = g_peak;
  while (now > peak && !g_peak.compare_exchange_weak(peak, now)) {
  }
  return block + kPrefix;
}

void release(void *ptr) {
  if (!ptr)
    return;
  auto *block = static_cast<uint8_t *>(ptr) - kPrefix;
  g_in_use -= *reinterpret_cast<size_t *>(block);
  g_free ? g_free(block) : std::free(block);
}

size_t memory_in_use() { return g_in_use; }
size_t memory_peak() { return g_peak; }
void memory_reset_peak() { g_peak = g_in_use.load(); }

const char *to_string(Status status) {
  switch (status) {
  case Status::Ok: return "ok";
  case Status::BadArgument: return "bad argument";
  case Status::OutOfMemory: return "out of memory";
  case Status::BadMagic: return "not a .pfr1 file";
  case Status::BadVersion: return "unsupported .pfr1 version";
  case Status::BadHeader: return "invalid header";
  case Status::BadHeaderCrc: return "header CRC mismatch";
  case Status::BadPayloadCrc: return "payload CRC mismatch";
  case Status::BadPixel: return "invalid pixel value";
  case Status::Truncated: return "truncated file";
  case Status::WrongPanel: return "image made for a different panel";
  case Status::BadPhoto: return "damaged photo";
  case Status::UnsupportedPhoto: return "unsupported kind of photo";
  case Status::PhotoTooLarge: return "photo too large";
  case Status::ReadFailed: return "the file cannot be read";
  case Status::WriteFailed: return "the file cannot be written";
  }
  return "?";
}

} // namespace pf
