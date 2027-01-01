#include "photoframe/png.h"
#include "photoframe/exif.h"
#include "photoframe/pfr.h"
#include <cstring>
#include <utility>

namespace pf {

static constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
enum : int { kGray = 0, kRgb = 2, kPalette = 3, kGrayAlpha = 4, kRgba = 6 };

static uint32_t get32(const uint8_t *d) { return uint32_t(d[0]) << 24 | uint32_t(d[1]) << 16 | uint32_t(d[2]) << 8 | d[3]; }
static bool is(const uint8_t *type, const char *name) { return std::memcmp(type, name, 4) == 0; }
static uint8_t on_white(int value, int alpha) { return uint8_t((value * alpha + 255 * (255 - alpha) + 127) / 255); }

bool is_png(Reader &file) {
  uint8_t start[8];
  const bool found = file.seek(0) && file.read(start, 8) == 8 && std::memcmp(start, kSignature, 8) == 0;
  return file.seek(0) && found;
}

// ---- Parts of the file ----

// A file is a list of parts called chunks: length, type, content, CRC32 of type and content.
Status Png::open(Reader &file) {
  constexpr size_t kMostExif = 16 * 1024; // the orientation is at the start, before the thumbnail
  file_ = &file;
  if (!is_png(file))
    return Status::BadPhoto;
  bool header_known = false;
  for (size_t at = sizeof(kSignature);;) {
    uint8_t start[8];
    if (!file.seek(at) || file.read(start, 8) != 8)
      return Status::Truncated;
    const uint32_t length = get32(start);
    const uint8_t *type = start + 4;
    if (length > 0x7FFFFFFF || header_known == is(type, "IHDR") || is(type, "IEND"))
      return Status::BadPhoto;
    if (!header_known) {
      uint8_t data[13];
      if (length != sizeof(data))
        return Status::BadPhoto;
      Status status = read_small(length, type, data, sizeof(data));
      if (status == Status::Ok)
        status = read_header(data);
      if (status != Status::Ok)
        return status;
      header_known = true;
    } else if (is(type, "PLTE")) {
      if (length == 0 || length % 3)
        return Status::BadPhoto;
      const Status status = read_small(length, type, palette_[0], sizeof(palette_));
      if (status != Status::Ok)
        return status;
      palette_size_ = int(length / 3);
    } else if (is(type, "tRNS")) {
      uint8_t data[256];
      const Status status = read_small(length, type, data, sizeof(data));
      if (status != Status::Ok)
        return status;
      if (color_ == kPalette) {
        for (int i = 0; i < palette_size_ && i < int(length); i++)
          for (uint8_t &value : palette_[i])
            value = on_white(value, data[i]);
      } else if (length == (color_ == kGray ? 2u : 6u)) {
        has_key_ = color_ == kGray || color_ == kRgb;
        for (size_t i = 0; i < length / 2; i++)
          key_[i] = uint16_t(data[i * 2] << 8 | data[i * 2 + 1]);
      }
    } else if (is(type, "eXIf")) {
      Buffer<uint8_t> data;
      if (data.resize(length < kMostExif ? length : kMostExif))
        orientation_ = read_exif_block(data.data(), file.read(data.data(), data.size())).orientation;
    } else if (is(type, "IDAT")) {
      if (color_ == kPalette && palette_size_ == 0)
        return Status::BadPhoto;
      chunk_left_ = length;
      chunk_crc_ = crc32(type, 4);
      return Status::Ok;
    } else if (type[0] >= 'A' && type[0] <= 'Z') { // it cannot be ignored
      return Status::UnsupportedPhoto;
    }
    at += size_t(length) + 12;
  }
}

Status Png::read_header(const uint8_t *data) {
  constexpr uint32_t kMostSide = 65535; // like JPEG
  const uint32_t w = get32(data), h = get32(data + 4);
  depth_ = data[8], color_ = data[9];
  switch (color_) {
  case kGray: channels_ = 1; break;
  case kPalette: channels_ = 1; break;
  case kGrayAlpha: channels_ = 2; break;
  case kRgb: channels_ = 3; break;
  case kRgba: channels_ = 4; break;
  default: return Status::BadPhoto;
  }
  const bool small = depth_ == 1 || depth_ == 2 || depth_ == 4;
  const bool depth_ok = depth_ == 8 || (depth_ == 16 && color_ != kPalette) || (small && channels_ == 1);
  if (w == 0 || h == 0 || !depth_ok || data[10] || data[11] || data[12] > 1)
    return Status::BadPhoto;
  if (w > kMostSide || h > kMostSide)
    return Status::PhotoTooLarge;
  size_ = {int(w), int(h)};
  row_bytes_ = (size_t(w) * size_t(channels_ * depth_) + 7) / 8 + 1;
  return data[12] ? Status::UnsupportedPhoto : Status::Ok;
}

// A chunk that has to fit in memory.
Status Png::read_small(uint32_t length, const uint8_t *type, uint8_t *to, size_t most) {
  uint8_t crc[4];
  if (length > most)
    return Status::BadPhoto;
  if (file_->read(to, length) != length || file_->read(crc, 4) != 4)
    return Status::Truncated;
  return crc32(to, length, crc32(type, 4)) == get32(crc) ? Status::Ok : Status::BadPhoto;
}

// At the end of a chunk of the picture. false if it is not intact.
bool Png::end_chunk() {
  uint8_t crc[4];
  if (file_->read(crc, 4) != 4)
    truncated_ = true;
  else if (get32(crc) != chunk_crc_)
    wrong_ = true;
  return !truncated_ && !wrong_;
}

// The picture can be split into many chunks, one after the other.
bool Png::refill() {
  while (!ended_ && chunk_left_ == 0) {
    uint8_t start[8];
    ended_ = true;
    if (!end_chunk())
      return false;
    if (file_->read(start, 8) != 8)
      truncated_ = true;
    else if (is(start + 4, "IDAT") && get32(start) <= 0x7FFFFFFF)
      ended_ = false, chunk_left_ = get32(start), chunk_crc_ = crc32(start + 4, 4);
  }
  if (ended_)
    return false;
  const size_t wanted = chunk_left_ < sizeof(input_) ? chunk_left_ : sizeof(input_);
  input_at_ = 0;
  input_size_ = file_->read(input_, wanted);
  chunk_left_ -= uint32_t(input_size_);
  chunk_crc_ = crc32(input_, input_size_, chunk_crc_);
  if (input_size_ < wanted)
    truncated_ = ended_ = true;
  return input_size_ > 0;
}

// ---- Deflate, RFC 1951 ----

inline void Png::need(int count) {
  while (bit_count_ < count) {
    if (input_at_ < input_size_ || refill())
      bits_ |= uint32_t(input_[input_at_++]) << bit_count_;
    else
      invented_ += 8;
    bit_count_ += 8;
  }
}

inline uint32_t Png::bits(int count) {
  need(count);
  const uint32_t value = bits_ & ((1u << count) - 1);
  bits_ >>= count;
  bit_count_ -= count;
  return value;
}

// false if there are more codes than possible. Fewer are accepted: those missing are an error only if they are met.
bool Png::Codes::build(const uint8_t *lengths, int symbol_count) {
  std::memset(this, 0, sizeof(*this));
  for (int i = 0; i < symbol_count; i++)
    count[lengths[i]]++;
  count[0] = 0;
  uint16_t code[16] = {}, place[16] = {};
  for (int length = 1, left = 1; length < 16; length++) {
    left = left * 2 - count[length];
    if (left < 0)
      return false;
    code[length] = uint16_t((code[length - 1] + count[length - 1]) << 1);
    place[length] = uint16_t(place[length - 1] + count[length - 1]);
  }
  for (int i = 0; i < symbol_count; i++) {
    const int length = lengths[i];
    if (!length)
      continue;
    symbols[place[length]++] = uint16_t(i);
    uint32_t forward = code[length]++, backward = 0; // codes are written from the highest bit
    if (length > kQuickBits)
      continue;
    for (int bit = 0; bit < length; bit++, forward >>= 1)
      backward = backward << 1 | (forward & 1);
    for (uint32_t at = backward; at < 1u << kQuickBits; at += 1u << length)
      quick[at] = uint16_t(i << 4 | length);
  }
  return true;
}

// -1 if the code does not exist.
inline int Png::symbol(const Codes &codes) {
  need(15);
  const uint16_t quick = codes.quick[bits_ & ((1u << kQuickBits) - 1)];
  if (quick) {
    bits_ >>= quick & 15;
    bit_count_ -= quick & 15;
    return quick >> 4;
  }
  int code = 0, first = 0, place = 0;
  for (int length = 1; length < 16; length++) {
    code |= int(bits_ >> (length - 1)) & 1;
    const int count = codes.count[length];
    if (code - first < count) {
      bits_ >>= length;
      bit_count_ -= length;
      return codes.symbols[place + code - first];
    }
    place += count;
    first = (first + count) << 1;
    code <<= 1;
  }
  return -1;
}

// false if something is wrong, or if all the rows have been sent.
bool Png::inflate() {
  const uint32_t method = bits(8), flags = bits(8);
  if ((method & 15) != 8 || method >> 4 > 7 || (method << 8 | flags) % 31 || flags & 0x20)
    return false;
  for (bool last = false; !last;) {
    last = bits(1);
    switch (bits(2)) {
    case 0:
      if (!stored_block())
        return false;
      break;
    case 1: {
      uint8_t lengths[288 + 30];
      for (int i = 0; i < 288; i++)
        lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
      std::memset(lengths + 288, 5, 30);
      if (!codes_[0].build(lengths, 288) || !codes_[1].build(lengths + 288, 30) || !coded_block())
        return false;
      break;
    }
    case 2:
      if (!read_codes() || !coded_block())
        return false;
      break;
    default: return false;
    }
    if (invented_ > bit_count_)
      return false;
  }
  return take(window_.data(), size_t(window_at_));
}

bool Png::stored_block() {
  bits(bit_count_ & 7); // from here on, whole bytes
  const uint32_t count = bits(16), check = bits(16);
  if ((count ^ check) != 0xFFFF)
    return false;
  for (uint32_t i = 0; i < count; i++)
    if (invented_ > bit_count_ || !put(uint8_t(bits(8))))
      return false;
  return true;
}

// The codes of a block are themselves compressed.
bool Png::read_codes() {
  static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  const int letters = int(bits(5)) + 257, distances = int(bits(5)) + 1, count = int(bits(4)) + 4;
  uint8_t lengths[288 + 32] = {};
  if (letters > 286)
    return false;
  for (int i = 0; i < count; i++)
    lengths[kOrder[i]] = uint8_t(bits(3));
  if (!codes_[0].build(lengths, 19))
    return false;
  for (int i = 0; i < letters + distances;) {
    const int code = symbol(codes_[0]);
    if (code < 0 || invented_ > bit_count_)
      return false;
    if (code < 16) {
      lengths[i++] = uint8_t(code);
      continue;
    }
    if (code == 16 && i == 0)
      return false;
    const uint8_t value = code == 16 ? lengths[i - 1] : 0;
    int times = code == 16 ? 3 + int(bits(2)) : code == 17 ? 3 + int(bits(3)) : 11 + int(bits(7));
    if (i + times > letters + distances)
      return false;
    while (times-- > 0)
      lengths[i++] = value;
  }
  return codes_[1].build(lengths + letters, distances) && codes_[0].build(lengths, letters);
}

bool Png::coded_block() {
  static constexpr uint16_t kLength[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                           31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static constexpr uint8_t kLengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static constexpr uint16_t kDistance[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                             193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  const Codes &letters = codes_[0], &distances = codes_[1];
  for (;;) {
    const int letter = symbol(letters);
    if (letter < 0 || invented_ > bit_count_)
      return false;
    if (letter < 256) {
      if (!put(uint8_t(letter)))
        return false;
      continue;
    }
    if (letter == 256)
      return true;
    if (letter > 285)
      return false;
    int length = kLength[letter - 257] + int(bits(kLengthBits[letter - 257]));
    const int place = symbol(distances);
    if (place < 0 || place > 29)
      return false;
    const int distance = kDistance[place] + int(bits(place < 4 ? 0 : place / 2 - 1));
    if (distance > (window_full_ ? kWindow : window_at_))
      return false;
    int from = window_at_ - distance;
    if (from >= 0 && window_at_ + length < kWindow) {
      uint8_t *to = window_.data() + window_at_;
      window_at_ += length;
      for (const uint8_t *source = to - distance; length > 0; length--)
        *to++ = *source++;
      continue;
    }
    for (; length > 0; length--, from++)
      if (!put(window_[size_t(from & (kWindow - 1))]))
        return false;
  }
}

inline bool Png::put(uint8_t value) {
  window_[size_t(window_at_++)] = value;
  if (window_at_ < kWindow)
    return true;
  window_at_ = 0;
  window_full_ = true;
  return take(window_.data(), kWindow);
}

// ---- Rows ----

// false when the picture is finished, or damaged.
bool Png::take(const uint8_t *data, size_t count) {
  while (count > 0 && y_ < size_.h) {
    const size_t missing = row_bytes_ - row_at_, now = count < missing ? count : missing;
    std::memcpy(row_ + row_at_, data, now);
    row_at_ += now, data += now, count -= now;
    if (row_at_ == row_bytes_ && !finish_row())
      return false;
  }
  return y_ < size_.h;
}

// Every byte was written as the difference from those already known: on the left, above, above on the left.
bool Png::finish_row() {
  uint8_t *row = row_ + 1;
  const uint8_t *above = above_ + 1;
  const size_t count = row_bytes_ - 1, pixel = size_t(channels_ * depth_ + 7) / 8;
  switch (*row_) {
  case 0: break;
  case 1:
    for (size_t i = pixel; i < count; i++)
      row[i] = uint8_t(row[i] + row[i - pixel]);
    break;
  case 2:
    for (size_t i = 0; i < count; i++)
      row[i] = uint8_t(row[i] + above[i]);
    break;
  case 3:
    for (size_t i = 0; i < count; i++)
      row[i] = uint8_t(row[i] + ((i < pixel ? 0 : row[i - pixel]) + above[i]) / 2);
    break;
  case 4:
    for (size_t i = 0; i < count; i++) {
      const int left = i < pixel ? 0 : row[i - pixel], up = above[i], corner = i < pixel ? 0 : above[i - pixel];
      const int to_left = up > corner ? up - corner : corner - up, to_up = left > corner ? left - corner : corner - left;
      const int sum = left + up - 2 * corner, to_corner = sum < 0 ? -sum : sum;
      row[i] = uint8_t(row[i] + (to_left <= to_up && to_left <= to_corner ? left : to_up <= to_corner ? up : corner));
    }
    break;
  default: wrong_ = true; return false;
  }
  convert_row(row);
  sink_(context_, rgb_.data());
  std::swap(row_, above_);
  row_at_ = 0;
  y_++;
  return true;
}

void Png::convert_row(const uint8_t *row) {
  uint8_t *to = rgb_.data();
  const int bytes = depth_ == 16 ? 2 : 1, step = channels_ * bytes; // of the 16 bit values only the highest byte is used
  if (channels_ == 1 && depth_ < 8) {
    const int most = (1 << depth_) - 1;
    for (int x = 0; x < size_.w; x++, to += 3) {
      const int bit = x * depth_, value = row[bit / 8] >> (8 - depth_ - bit % 8) & most;
      if (color_ == kPalette)
        std::memcpy(to, palette_[value], 3);
      else
        to[0] = to[1] = to[2] = has_key_ && value == key_[0] ? 255 : uint8_t(value * 255 / most);
    }
    return;
  }
  for (int x = 0; x < size_.w; x++, row += step, to += 3) {
    if (color_ == kPalette) {
      std::memcpy(to, palette_[*row], 3);
      continue;
    }
    const bool colors = channels_ >= 3;
    to[0] = row[0];
    to[1] = colors ? row[bytes] : row[0];
    to[2] = colors ? row[bytes * 2] : row[0];
    int alpha = 255;
    if (channels_ == 2 || channels_ == 4) {
      alpha = row[step - bytes];
    } else if (has_key_) {
      bool same = true;
      for (int i = 0; i < channels_; i++)
        same = same && key_[i] == (bytes == 2 ? row[i * 2] << 8 | row[i * 2 + 1] : row[i]);
      alpha = same ? 0 : 255;
    }
    if (alpha < 255)
      for (int i = 0; i < 3; i++)
        to[i] = on_white(to[i], alpha);
  }
}

Status Png::decode(Sink sink, void *context) {
  if (!file_ || size_.w == 0 || codes_.size())
    return Status::BadArgument;
  sink_ = sink, context_ = context;
  if (!codes_.resize(2) || !window_.resize(kWindow) || !rows_.resize(row_bytes_ * 2) || !rgb_.resize(size_t(size_.w) * 3))
    return Status::OutOfMemory;
  row_ = rows_.data(), above_ = row_ + row_bytes_;
  inflate();
  // The CRC tells whether the last rows are good too.
  while (y_ == size_.h && !ended_ && chunk_left_ > 0)
    refill();
  if (y_ == size_.h && !ended_)
    end_chunk();
  return truncated_ ? Status::Truncated : y_ < size_.h || wrong_ ? Status::BadPhoto : Status::Ok;
}

Status render_png(Reader &file, const Panel &panel, RenderOptions options, Frame &frame) {
  Png png;
  Renderer renderer;
  Status status = png.open(file);
  if (status != Status::Ok)
    return status;
  options.exif = png.orientation();
  status = renderer.begin(panel, png.size(), options, frame);
  if (status == Status::Ok)
    status = png.decode([](void *to, const uint8_t *rgb) { static_cast<Renderer *>(to)->push(rgb); }, &renderer);
  return status == Status::Ok && !renderer.complete() ? Status::BadPhoto : status;
}

} // namespace pf
