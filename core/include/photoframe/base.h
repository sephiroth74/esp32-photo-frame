// Basic types of the engine: results, geometry and memory.
#pragma once
#include <cstddef>
#include <cstdint>

namespace pf {

enum class Status : uint8_t {
  Ok = 0,
  BadArgument,
  OutOfMemory,
  BadMagic,
  BadVersion,
  BadHeader,
  BadHeaderCrc,
  BadPayloadCrc,
  BadPixel,
  Truncated,
  WrongPanel,       // the image is for a panel with a different size or different colors
  BadPhoto,         // damaged, or not a photo
  UnsupportedPhoto, // a kind of file that this frame does not read
  PhotoTooLarge,    // beyond the limits of the board
  ReadFailed,       // the file is missing, or the card does not respond
  WriteFailed,      // the card is full, write-protected, or does not respond
};

const char *to_string(Status status);

struct Size {
  int w = 0, h = 0;
  bool operator==(const Size &o) const { return w == o.w && h == o.h; }
};

struct Point {
  int x = 0, y = 0;
};

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool empty() const { return w <= 0 || h <= 0; }
  bool operator==(const Rect &o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

struct Date {
  int year = 0, month = 0, day = 0, weekday = 0; // month 1-12, 0 = unknown; weekday 0 = Sunday
  bool operator==(const Date &) const = default;
};

// Rectangle in fractions 0..1 of the upright image.
struct RectF {
  float x = 0, y = 0, w = 0, h = 0;
  bool empty() const { return !(w > 0 && h > 0); }
};

// On the board large buffers must go to PSRAM: the firmware sets its own functions here.
using AllocFn = void *(*)(size_t);
using FreeFn = void (*)(void *);
void set_allocator(AllocFn alloc, FreeFn free);
void *allocate(size_t bytes);
void release(void *ptr);

// Memory requested through allocate(): current and peak. Used to check that everything fits in PSRAM.
size_t memory_in_use();
size_t memory_peak();
void memory_reset_peak();

// Heap array that never throws: resize() returns false if there is not enough memory.
template <typename T> class Buffer {
public:
  Buffer() = default;
  ~Buffer() { release(data_); }
  Buffer(const Buffer &) = delete;
  Buffer &operator=(const Buffer &) = delete;

  bool resize(size_t count) { // the content is zeroed
    release(data_);
    size_ = 0;
    data_ = nullptr;
    if (count == 0)
      return true;
    if (count > SIZE_MAX / sizeof(T))
      return false;
    data_ = static_cast<T *>(allocate(count * sizeof(T)));
    if (!data_)
      return false;
    size_ = count;
    for (size_t i = 0; i < count; i++)
      data_[i] = T{};
    return true;
  }

  // The same, but what is there stays. If there is not enough memory nothing changes.
  bool extend(size_t count) {
    Buffer<T> more;
    if (count <= size_)
      return true;
    if (!more.resize(count))
      return false;
    for (size_t i = 0; i < size_; i++)
      more.data_[i] = data_[i];
    swap(more);
    return true;
  }
  void swap(Buffer &other) {
    T *const data = data_;
    const size_t size = size_;
    data_ = other.data_, size_ = other.size_;
    other.data_ = data, other.size_ = size;
  }

  T *data() { return data_; }
  const T *data() const { return data_; }
  size_t size() const { return size_; }
  T &operator[](size_t i) { return data_[i]; }
  const T &operator[](size_t i) const { return data_[i]; }

private:
  T *data_ = nullptr;
  size_t size_ = 0;
};

} // namespace pf
