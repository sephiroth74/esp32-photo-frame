#include "photoframe/progressive.h"
#include "photoframe/exif.h"
#include "sin_pi.h"
#include <bit>
#include <cstring>

namespace pf {

static constexpr int kStart = 0xD8, kEnd = 0xD9, kScan = 0xDA, kQuant = 0xDB, kRestartEvery = 0xDD, kHuffman = 0xC4;
static constexpr int kProgressive = 0xC2, kExif = 0xE1, kAdobe = 0xEE;
static constexpr int64_t kMostPixels = 128 * 1024 * 1024; // so that no size overflows on a 32-bit board
static constexpr int kMostScans = 100;                    // real photos have about ten

// Row and column (row * 8 + column) of the coefficients, in file order.
static constexpr uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                        41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                        30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static int ceil_div(int a, int b) { return (a + b - 1) / b; }

// ---- Segments ----

int ProgressiveJpeg::byte() {
  if (input_at_ == input_size_) {
    input_size_ = ended_ ? 0 : read_(context_, input_, sizeof(input_));
    input_at_ = 0;
    if (input_size_ == 0) {
      ended_ = true;
      return -1;
    }
  }
  return input_[input_at_++];
}

int ProgressiveJpeg::word() {
  const int high = byte(), low = byte();
  return low < 0 ? -1 : high << 8 | low;
}

bool ProgressiveJpeg::skip(int length) {
  while (length-- > 0)
    if (byte() < 0)
      return false;
  return true;
}

Status ProgressiveJpeg::next_marker(int &marker) {
  marker = marker_;
  marker_ = 0;
  if (marker)
    return Status::Ok;
  int value = 0;
  while (value == 0) { // FF 00 is not a marker
    while (value >= 0 && value != 0xFF)
      value = byte();
    while (value == 0xFF)
      value = byte();
  }
  marker = value;
  return value < 0 ? Status::Truncated : Status::Ok;
}

Status ProgressiveJpeg::read_exif_segment(int length) {
  // read_exif() wants the start of a JPEG file.
  Buffer<uint8_t> file;
  if (!file.resize(size_t(length) + 6))
    return Status::OutOfMemory;
  const uint8_t start[6] = {0xFF, kStart, 0xFF, kExif, uint8_t((length + 2) >> 8), uint8_t(length + 2)};
  std::memcpy(file.data(), start, sizeof(start));
  for (int i = 0; i < length; i++) {
    const int value = byte();
    if (value < 0)
      return Status::Truncated;
    file[6 + i] = uint8_t(value);
  }
  if (length >= 6 && std::memcmp(file.data() + 6, "Exif\0\0", 6) == 0) { // the same marker is used for other data too
    orientation_ = read_exif(file.data(), file.size()).orientation;
    exif_known_ = true;
  }
  return Status::Ok;
}

// Reads a segment found before or between the scans.
Status ProgressiveJpeg::read_tables(int marker) {
  if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) // without data
    return Status::Ok;
  int length = word() - 2;
  if (length < 0)
    return ended_ ? Status::Truncated : Status::BadPhoto;

  if (marker == kExif && !exif_known_)
    return read_exif_segment(length);

  if (marker == kAdobe && length >= 12) {
    uint8_t text[12];
    for (uint8_t &value : text)
      value = uint8_t(byte());
    plain_rgb_ = std::memcmp(text, "Adobe", 5) == 0 && text[11] == 0;
    length -= 12;
  }

  if (marker == kRestartEvery) {
    if (length < 2)
      return Status::BadPhoto;
    restart_every_ = word();
    length -= 2;
  }

  while (marker == kQuant && length > 0) {
    const int info = byte(), index = info & 15, size = info >> 4 ? 2 : 1;
    if (info < 0 || index > 3 || length < 1 + 64 * size)
      return Status::BadPhoto;
    for (uint16_t &value : quant_[index])
      value = uint16_t(size == 2 ? word() : byte());
    quant_known_[index] = true;
    length -= 1 + 64 * size;
  }

  while (marker == kHuffman && length > 0) {
    const int info = byte(), index = info & 15;
    if (info < 0 || info >> 4 > 1 || index > 3 || length < 17)
      return Status::BadPhoto;
    Huffman &table = tables_[(info >> 4) * 4 + index];
    std::memset(&table, 0, sizeof(table));
    int counts[17], total = 0;
    for (int i = 1; i <= 16; i++)
      total += counts[i] = byte() & 0xFF;
    if (total > 256 || length < 17 + total)
      return Status::BadPhoto;
    for (int i = 0; i < total; i++)
      table.values[i] = uint8_t(byte());
    int code = 0, at = 0;
    for (int size = 1; size <= 16; size++, code <<= 1) {
      table.offset[size] = at - code;
      if (code + counts[size] > 1 << size)
        return Status::BadPhoto;
      for (int i = 0; i < counts[size]; i++, code++, at++)
        if (size <= kLookBits)
          for (int k = code << (kLookBits - size); k < (code + 1) << (kLookBits - size); k++)
            table.look_length[k] = uint8_t(size), table.look_value[k] = table.values[at];
      table.last_code[size] = code - 1; // smaller than every code of this length if there are none
    }
    table.known = true;
    length -= 17 + total;
  }
  return skip(length) ? Status::Ok : Status::Truncated;
}

Status ProgressiveJpeg::read_frame(int length) {
  const int depth = byte();
  size_.h = word();
  size_.w = word();
  parts_ = byte();
  if (ended_)
    return Status::Truncated;
  if (depth != 8 || (parts_ != 1 && parts_ != 3) || length != 6 + 3 * parts_)
    return Status::UnsupportedPhoto;
  if (size_.w <= 0 || size_.h <= 0)
    return Status::BadPhoto;
  if (int64_t(size_.w) * size_.h > kMostPixels)
    return Status::OutOfMemory;
  for (int i = 0; i < parts_; i++) {
    Part &part = part_[i];
    part.id = byte();
    const int sampling = byte();
    part.h = sampling >> 4, part.v = sampling & 15;
    part.quant_index = byte();
    if (sampling < 0 || part.h < 1 || part.h > 4 || part.v < 1 || part.v > 4 || part.quant_index < 0 || part.quant_index > 3)
      return Status::BadPhoto;
    if (parts_ == 1)
      part.h = part.v = 1; // alone, the blocks simply follow one another
    most_h_ = part.h > most_h_ ? part.h : most_h_;
    most_v_ = part.v > most_v_ ? part.v : most_v_;
  }
  const int columns = ceil_div(size_.w, 8 * most_h_), rows = ceil_div(size_.h, 8 * most_v_);
  for (int i = 0; i < parts_; i++) {
    Part &part = part_[i];
    part.columns = columns * part.h, part.rows = rows * part.v;
    part.own_columns = ceil_div(ceil_div(size_.w * part.h, most_h_), 8);
    part.own_rows = ceil_div(ceil_div(size_.h * part.v, most_v_), 8);
  }
  return Status::Ok;
}

Status ProgressiveJpeg::open(ReadFn read, void *context) {
  read_ = read;
  context_ = context;
  if (word() != (0xFF00 | kStart))
    return Status::BadPhoto;
  if (!tables_.resize(8))
    return Status::OutOfMemory;
  while (true) {
    int marker;
    Status status = next_marker(marker);
    if (status != Status::Ok)
      return status;
    if (marker == kProgressive) {
      const int length = word() - 2;
      return length < 0 ? Status::Truncated : read_frame(length);
    }
    if (marker == kScan || marker == kEnd)
      return Status::BadPhoto;
    if (marker >= 0xC0 && marker <= 0xCF && marker != kHuffman && marker != 0xC8 && marker != 0xCC)
      return Status::UnsupportedPhoto; // plain, or one of the rare kinds
    if ((status = read_tables(marker)) != Status::Ok)
      return status;
  }
}

// ---- Bits of the picture ----

void ProgressiveJpeg::fill() {
  while (bit_count_ <= 24) {
    int value = 0;
    if (!marker_ && !ended_) {
      value = byte();
      if (value == 0xFF) {
        int next = byte();
        while (next == 0xFF)
          next = byte();
        if (next > 0)
          marker_ = next;
      }
    }
    if (marker_ || ended_) {
      value = 0;
      invented_ += 8;
    }
    bits_ |= uint32_t(value) << (24 - bit_count_);
    bit_count_ += 8;
  }
}

int ProgressiveJpeg::bits(int count) {
  if (count == 0)
    return 0;
  if (bit_count_ < count)
    fill();
  const int value = int(bits_ >> (32 - count));
  bits_ <<= count;
  bit_count_ -= count;
  damaged_ |= bit_count_ < invented_;
  return value;
}

int ProgressiveJpeg::symbol(const Huffman &table) {
  if (bit_count_ < 16)
    fill();
  const uint32_t look = bits_ >> (32 - kLookBits);
  int length = table.look_length[look], value = table.look_value[look];
  if (length == 0) {
    for (length = kLookBits + 1; length <= 16; length++) {
      const int32_t code = int32_t(bits_ >> (32 - length));
      if (code <= table.last_code[length]) {
        value = table.values[(code + table.offset[length]) & 0xFF];
        break;
      }
    }
    if (length > 16) {
      damaged_ = true;
      return 0;
    }
  }
  bits_ <<= length;
  bit_count_ -= length;
  damaged_ |= bit_count_ < invented_;
  return value;
}

// Coefficients are written as their number of bits, followed by the bits.
static int extend(int value, int count) { return count && value < 1 << (count - 1) ? value - (1 << count) + 1 : value; }

bool ProgressiveJpeg::restart() {
  bits_ = 0;
  bit_count_ = invented_ = 0;
  run_ = 0;
  for (Part &part : part_)
    part.last_dc = 0;
  int marker;
  return next_marker(marker) == Status::Ok && marker >= 0xD0 && marker <= 0xD7;
}

// ---- Coefficients ----

void ProgressiveJpeg::first_dc(const Scan &scan, int index, int16_t *kept) {
  const int count = symbol(tables_[scan.dc[index]]);
  if (count > 15) {
    damaged_ = true;
    return;
  }
  Part &part = part_[scan.part[index]];
  part.last_dc = int16_t(part.last_dc + extend(bits(count), count));
  if (kept)
    kept[0] = int16_t(part.last_dc * (1 << scan.low));
}

void ProgressiveJpeg::first_ac(const Scan &scan, uint64_t &filled, int16_t *kept) {
  if (run_ > 0) {
    run_--;
    return;
  }
  const Huffman &table = tables_[scan.ac];
  for (int k = scan.from; k <= scan.to; k++) {
    const int code = symbol(table), zeros = code >> 4, count = code & 15;
    if (count) {
      k += zeros;
      const int value = extend(bits(count), count);
      if (k > scan.to) {
        damaged_ = true;
        return;
      }
      filled |= uint64_t(1) << k;
      if (kept && slot_[k] >= 0)
        kept[slot_[k]] = int16_t(value * (1 << scan.low));
    } else if (zeros == 15) {
      k += 15;
    } else {
      run_ = (1 << zeros) + bits(zeros) - 1; // this block and the next ones have nothing else
      return;
    }
  }
}

// Adds one bit of precision. Coefficients already met take one bit each, even when they are not kept.
void ProgressiveJpeg::refine_ac(const Scan &scan, uint64_t &filled, int16_t *kept) {
  const auto refine = [&](int k) {
    if (bits(1) && kept && slot_[k] >= 0) {
      int16_t &value = kept[slot_[k]];
      value = int16_t(value + (value < 0 ? -(1 << scan.low) : 1 << scan.low));
    }
  };
  int k = scan.from;
  if (run_ == 0) {
    const Huffman &table = tables_[scan.ac];
    for (; k <= scan.to; k++) {
      const int code = symbol(table), count = code & 15;
      int zeros = code >> 4, value = 0;
      if (count) {
        value = bits(1) ? 1 << scan.low : -(1 << scan.low);
      } else if (zeros < 15) {
        run_ = (1 << zeros) + bits(zeros);
        break;
      }
      for (; k <= scan.to; k++) {
        if (filled >> k & 1)
          refine(k);
        else if (zeros-- == 0)
          break;
      }
      if (count) {
        if (k > scan.to) {
          damaged_ = true;
          return;
        }
        filled |= uint64_t(1) << k;
        if (kept && slot_[k] >= 0)
          kept[slot_[k]] = int16_t(value);
      }
    }
  }
  if (run_ > 0) {
    if (k <= scan.to) {
      const uint64_t band = (~uint64_t(0) >> (63 - scan.to)) & (~uint64_t(0) << k);
      for (uint64_t left = filled & band; left; left &= left - 1)
        refine(std::countr_zero(left));
    }
    run_--;
  }
}

void ProgressiveJpeg::decode_block(const Scan &scan, int index, int x, int y) {
  Part &part = part_[scan.part[index]];
  const int kx = x - part.first_x, ky = y - part.first_y;
  int16_t *kept = nullptr;
  if (kx >= 0 && ky >= 0 && kx < part.kept_columns && ky < part.kept_rows)
    kept = part.kept.data() + (size_t(ky) * part.kept_columns + kx) * detail_ * detail_;
  if (scan.from == 0) {
    if (scan.high == 0)
      first_dc(scan, index, kept);
    else if (bits(1) && kept)
      kept[0] = int16_t(kept[0] | 1 << scan.low);
    return;
  }
  uint64_t &filled = part.filled[size_t(y) * part.columns + x];
  scan.high == 0 ? first_ac(scan, filled, kept) : refine_ac(scan, filled, kept);
}

Status ProgressiveJpeg::read_scan() {
  Scan scan = {};
  const int length = word() - 2;
  scan.count = byte();
  if (ended_)
    return Status::Truncated;
  if (scan.count < 1 || scan.count > parts_ || length != 4 + 2 * scan.count)
    return Status::BadPhoto;
  int ac = 0;
  for (int i = 0; i < scan.count; i++) {
    const int id = byte(), tables = byte();
    int found = 0;
    while (found < parts_ && part_[found].id != id)
      found++;
    for (int k = 0; k < i; k++)
      if (scan.part[k] == found)
        return Status::BadPhoto;
    if (found == parts_ || tables < 0 || tables >> 4 > 3 || (tables & 15) > 3)
      return Status::BadPhoto;
    scan.part[i] = found, scan.dc[i] = tables >> 4, ac = tables & 15;
    Part &part = part_[found];
    if (!part.quant_known) { // the table could change later for the other parts
      if (!quant_known_[part.quant_index])
        return Status::BadPhoto;
      for (int k = 0; k < 64; k++)
        if (slot_[k] >= 0)
          part.quant[slot_[k]] = quant_[part.quant_index][k];
      part.quant_known = true;
    }
  }
  scan.ac = 4 + ac;
  scan.from = byte(), scan.to = byte();
  const int precision = byte();
  if (precision < 0)
    return Status::Truncated;
  scan.high = precision >> 4, scan.low = precision & 15;
  const bool dc = scan.from == 0;
  if (scan.to > 63 || (dc ? scan.to != 0 : scan.to < scan.from || scan.count != 1) || scan.low > 13)
    return Status::BadPhoto;
  for (int i = 0; i < scan.count; i++)
    if (dc && scan.high == 0 && !tables_[scan.dc[i]].known)
      return Status::BadPhoto;
  if (!dc && !tables_[scan.ac].known)
    return Status::BadPhoto;

  bits_ = 0;
  bit_count_ = invented_ = run_ = 0;
  for (Part &part : part_)
    part.last_dc = 0;
  const Part &alone = part_[scan.part[0]];
  const bool mixed = scan.count > 1;
  const int columns = mixed ? alone.columns / alone.h : alone.own_columns, rows = mixed ? alone.rows / alone.v : alone.own_rows;
  int left = restart_every_;
  for (int y = 0; y < rows; y++)
    for (int x = 0; x < columns; x++) {
      if (restart_every_ && left-- == 0) {
        if (!restart())
          return Status::BadPhoto;
        left = restart_every_ - 1;
      }
      if (mixed) {
        for (int i = 0; i < scan.count; i++) {
          const Part &part = part_[scan.part[i]];
          for (int v = 0; v < part.v; v++)
            for (int h = 0; h < part.h; h++)
              decode_block(scan, i, x * part.h + h, y * part.v + v);
        }
      } else {
        decode_block(scan, 0, x, y);
      }
      if (damaged_)
        return ended_ ? Status::Truncated : Status::BadPhoto;
    }
  return Status::Ok;
}

// ---- From coefficients to pixels ----

// With fewer coefficients than 8x8 the same waves are drawn on fewer pixels: a good reduction, with much less memory.
void ProgressiveJpeg::draw_block(const Part &part, uint64_t filled, const int16_t *kept, uint8_t *out, int stride) const {
  constexpr int kFirstShift = 9, kLastShift = 24 - kFirstShift, kHalf = 1 << (kLastShift - 1);
  const auto value = [&](int i) { // the limit is beyond any real photo, and keeps the sums below 32 bits
    const int32_t v = kept[i] * part.quant[i];
    return v < -4095 ? -4095 : (v > 4095 ? 4095 : v);
  };
  const auto to_byte = [](int32_t v) { return uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v)); };
  const int n = detail_;
  if (filled == 0) { // flat
    const uint8_t flat = to_byte((value(0) + 4 + 1024) >> 3);
    for (int y = 0; y < n; y++, out += stride)
      std::memset(out, flat, n);
    return;
  }
  int32_t half[64];
  for (int u = 0; u < n; u++) {
    int32_t column[8], any = 0;
    for (int v = 0; v < n; v++)
      any |= column[v] = value(v * n + u);
    for (int y = 0; y < n; y++) {
      int32_t sum = 0;
      if (any)
        for (int v = 0; v < n; v++)
          sum += wave_[y * n + v] * column[v];
      half[y * n + u] = (sum + (1 << (kFirstShift - 1))) >> kFirstShift;
    }
  }
  for (int y = 0; y < n; y++, out += stride)
    for (int x = 0; x < n; x++) {
      int32_t sum = kHalf + (128 << kLastShift);
      for (int u = 0; u < n; u++)
        sum += wave_[x * n + u] * half[y * n + u];
      out[x] = to_byte(sum >> kLastShift);
    }
}

Status ProgressiveJpeg::reserve(int detail, Rect crop) {
  const Size whole = detail >= 1 && detail <= 8 ? scaled(detail) : Size{};
  if (!parts_ || crop.empty() || crop.x < 0 || crop.y < 0 || crop.x + crop.w > whole.w || crop.y + crop.h > whole.h)
    return Status::BadArgument;
  detail_ = 0; // until everything is ready
  crop_ = crop;
  for (int k = 0; k < 64; k++) {
    const int row = kZigzag[k] >> 3, column = kZigzag[k] & 7;
    slot_[k] = int8_t(row < detail && column < detail ? row * detail + column : -1);
  }
  for (int x = 0; x < detail; x++)
    for (int u = 0; u < detail; u++) {
      const float cosine = sin_pi(float((2 * x + 1) * u) / float(2 * detail) + 0.5f);
      wave_[x * detail + u] = int32_t(std::floor(cosine * (u ? 0.5f : 0.35355339f) * 4096.0f + 0.5f));
    }
  const int step_x = most_h_ * detail, step_y = most_v_ * detail;
  const int first_x = crop.x / step_x, first_y = crop.y / step_y;
  const int columns = (crop.x + crop.w - 1) / step_x - first_x + 1, rows = (crop.y + crop.h - 1) / step_y - first_y + 1;
  for (int i = 0; i < parts_; i++) {
    Part &part = part_[i];
    part.first_x = first_x * part.h, part.first_y = first_y * part.v;
    part.kept_columns = columns * part.h, part.kept_rows = rows * part.v;
    if (!part.filled.resize(size_t(part.columns) * part.rows) ||
        !part.kept.resize(size_t(part.kept_columns) * part.kept_rows * detail * detail))
      return Status::OutOfMemory;
  }
  detail_ = detail;
  return Status::Ok;
}

Status ProgressiveJpeg::draw(Sink sink, void *context) {
  const Rect &crop = crop_;
  const int step_y = most_v_ * detail_, end = crop.y + crop.h;
  Buffer<uint8_t> pixels[kMostParts], row;
  Buffer<uint16_t> from[kMostParts]; // the colors have fewer pixels than the brightness
  if (!row.resize(size_t(scaled(detail_).w) * 3))
    return Status::OutOfMemory;
  for (int i = 0; i < parts_; i++) {
    const Part &part = part_[i];
    if (!pixels[i].resize(size_t(part.kept_columns) * detail_ * part.v * detail_) || !from[i].resize(crop.w))
      return Status::OutOfMemory;
    const int left = part.first_x / part.h * most_h_ * detail_;
    for (int x = 0; x < crop.w; x++)
      from[i][x] = uint16_t((crop.x + x - left) * part.h / most_h_);
  }
  const int first = part_[0].first_y / part_[0].v, rows = part_[0].kept_rows / part_[0].v;
  for (int step = 0; step < rows; step++) {
    for (int i = 0; i < parts_; i++) {
      const Part &part = part_[i];
      const int stride = part.kept_columns * detail_;
      for (int v = 0; v < part.v; v++)
        for (int x = 0; x < part.kept_columns; x++) {
          const int y = step * part.v + v;
          draw_block(part, part.filled[size_t(part.first_y + y) * part.columns + part.first_x + x],
                     part.kept.data() + (size_t(y) * part.kept_columns + x) * detail_ * detail_,
                     pixels[i].data() + size_t(v) * detail_ * stride + x * detail_, stride);
        }
    }
    for (int k = 0; k < step_y; k++) {
      const int y = (first + step) * step_y + k;
      if (y < crop.y || y >= end)
        continue;
      const uint8_t *in[kMostParts];
      for (int i = 0; i < parts_; i++)
        in[i] = pixels[i].data() + size_t(k * part_[i].v / most_v_) * part_[i].kept_columns * detail_;
      uint8_t *out = row.data() + size_t(crop.x) * 3;
      for (int x = 0; x < crop.w; x++, out += 3) {
        const int a = in[0][from[0][x]];
        if (parts_ == 1) {
          out[0] = out[1] = out[2] = uint8_t(a);
          continue;
        }
        const int b = in[1][from[1][x]], c = in[2][from[2][x]];
        if (plain_rgb_) {
          out[0] = uint8_t(a), out[1] = uint8_t(b), out[2] = uint8_t(c);
          continue;
        }
        const int cb = b - 128, cr = c - 128, luma = (a << 16) + 32768;
        const int rgb[3] = {(luma + 91881 * cr) >> 16, (luma - 22554 * cb - 46802 * cr) >> 16, (luma + 116130 * cb) >> 16};
        for (int j = 0; j < 3; j++)
          out[j] = uint8_t(rgb[j] < 0 ? 0 : (rgb[j] > 255 ? 255 : rgb[j]));
      }
      sink(context, row.data());
    }
  }
  return Status::Ok;
}

Status ProgressiveJpeg::decode(Sink sink, void *context) {
  if (!detail_)
    return Status::BadArgument;
  Status status = Status::Ok;
  int marker = 0, scans = 0;
  while (status == Status::Ok && (status = next_marker(marker)) == Status::Ok && marker != kEnd) {
    if (marker == kScan)
      status = ++scans > kMostScans ? Status::BadPhoto : read_scan();
    else
      status = read_tables(marker);
  }
  if (status != Status::Ok)
    return status;
  for (int i = 0; i < parts_; i++)
    if (!part_[i].quant_known)
      return Status::BadPhoto; // a part never arrived
  tables_.resize(0);
  return draw(sink, context);
}

Status render_progressive(ReadFn read, void *context, const Panel &panel, RenderOptions options, Frame &frame) {
  ProgressiveJpeg jpeg;
  Status status = jpeg.open(read, context);
  if (status != Status::Ok)
    return status;
  options.exif = jpeg.orientation();
  const Size target = options.dest.empty() ? panel.viewer(options.rotation) : Size{options.dest.w, options.dest.h};
  const Rect upright = cover_crop(upright_size(jpeg.size(), options.exif), target, options.focus);
  int needed = 1;
  while (needed < 8 && upright.w * needed < target.w * 8) // enough pixels, and no more
    needed++;
  Renderer renderer;
  Size size;
  Rect crop;
  int detail = needed;
  do {
    size = jpeg.scaled(detail);
    crop = source_crop(size, target, options);
    if ((status = jpeg.reserve(detail, crop)) == Status::Ok)
      status = renderer.begin(panel, size, options, frame);
  } while (status == Status::OutOfMemory && --detail * 2 >= needed);
  if (status != Status::Ok)
    return status;
  Buffer<uint8_t> blank;
  if (!blank.resize(size_t(size.w) * 3))
    return Status::OutOfMemory;
  for (int y = 0; y < crop.y; y++)
    renderer.push(blank.data());
  status = jpeg.decode([](void *to, const uint8_t *rgb) { static_cast<Renderer *>(to)->push(rgb); }, &renderer);
  return status == Status::Ok && !renderer.complete() ? Status::BadPhoto : status;
}

} // namespace pf
