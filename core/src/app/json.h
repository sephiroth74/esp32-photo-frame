// The JSON library, with the same options in every file that uses it. Only what is needed: it also keeps the code small.
#pragma once
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 0
#define ARDUINOJSON_ENABLE_ARDUINO_STREAM 0
#define ARDUINOJSON_ENABLE_ARDUINO_PRINT 0
#define ARDUINOJSON_ENABLE_STD_STREAM 0
#define ARDUINOJSON_ENABLE_STD_STRING 0
#include "arduinojson/ArduinoJson.h"
#include "photoframe/base.h"
#include <algorithm>
#include <cstring>

namespace pf {

// For long answers: one large block after the other, which on the board leaves to the WiFi the memory it needs. Everything goes
// away together with the JSON, which must be declared after this.
struct JsonMemory final : ArduinoJson::Allocator {
  JsonMemory() = default;
  JsonMemory(const JsonMemory &) = delete;
  JsonMemory &operator=(const JsonMemory &) = delete;
  ~JsonMemory() {
    while (Block *block = blocks_) {
      blocks_ = block->before;
      release(block);
    }
  }
  void *allocate(size_t size) override {
    const size_t needed = kPrefix + round_up(size);
    if (!blocks_ || blocks_->size - blocks_->used < needed) {
      const size_t bytes = std::max(kBlock, sizeof(Block) + needed);
      auto *block = static_cast<Block *>(pf::allocate(bytes));
      if (!block)
        return nullptr;
      *block = {blocks_, bytes, sizeof(Block)};
      blocks_ = block;
    }
    char *start = reinterpret_cast<char *>(blocks_) + blocks_->used;
    *reinterpret_cast<size_t *>(start) = size;
    blocks_->used += needed;
    return last_ = start + kPrefix;
  }
  void deallocate(void *pointer) override {
    if (pointer && pointer == last_)
      blocks_->used = size_t(last_ - kPrefix - reinterpret_cast<char *>(blocks_)), last_ = nullptr;
  }
  // The text being read grows, and it is almost always the last one.
  void *reallocate(void *pointer, size_t size) override {
    if (!pointer)
      return allocate(size);
    size_t &before = *reinterpret_cast<size_t *>(static_cast<char *>(pointer) - kPrefix);
    if (pointer == last_) {
      const size_t start = size_t(last_ - reinterpret_cast<char *>(blocks_));
      if (start + round_up(size) <= blocks_->size) {
        blocks_->used = start + round_up(size);
        before = size;
        return pointer;
      }
    }
    void *more = allocate(size);
    if (more)
      std::memcpy(more, pointer, std::min(size, before));
    return more;
  }

private:
  struct Block {
    Block *before;
    size_t size, used;
    size_t unused = 0;
  };
  static constexpr size_t kBlock = 80 * 1024, kPrefix = 16;
  static size_t round_up(size_t size) { return (size + 15) & ~size_t(15); }
  static_assert(sizeof(Block) % 16 == 0);
  Block *blocks_ = nullptr;
  char *last_ = nullptr;
};

// false if memory runs out. The text ends with a zero, included in text.size().
template <typename Document> bool write_json(const Document &document, Buffer<char> &text) {
  const size_t length = measureJson(document);
  return !document.overflowed() && text.resize(length + 1) && serializeJson(document, text.data(), text.size()) == length;
}

} // namespace pf
