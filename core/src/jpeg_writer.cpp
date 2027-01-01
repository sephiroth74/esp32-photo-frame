#include "photoframe/jpeg_writer.h"
#include <cstring>
#include <initializer_list>

namespace pf {

namespace {

// Position of every value in the file.
constexpr uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// From the JPEG standard: how much every value can be rounded at quality 50, in the order of the file.
constexpr uint8_t kRounding[2][64] = {
    {
        16, 11, 12, 14, 12, 10, 16, 14, 13, 14, 18, 17, 16, 19, 24, 40,
        26, 24, 22, 22, 24, 49, 35, 37, 29, 40, 58, 51, 61, 60, 57, 51,
        56, 55, 64, 72, 92, 78, 64, 68, 87, 69, 55, 56, 80, 109, 81, 87,
        95, 98, 103, 104, 103, 62, 77, 113, 121, 112, 100, 120, 92, 101, 103, 99},
    {
        17, 18, 18, 24, 21, 24, 47, 26, 26, 47, 99, 66, 56, 66, 99, 99,
        99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
        99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
        99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99}};

// The codes suggested there, as they are written in the file: how many for every length, then their meaning.
constexpr uint8_t kCodes[416] = {
    0, 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
    11, 16, 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125, 1, 2, 3, 0, 4, 17, 5, 18, 33, 49,
    65, 6, 19, 81, 97, 7, 34, 113, 20, 50, 129, 145, 161, 8, 35, 66, 177, 193, 21, 82, 209, 240, 36, 51, 98, 114, 130, 9,
    10, 22, 23, 24, 25, 26, 37, 38, 39, 40, 41, 42, 52, 53, 54, 55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83,
    84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103, 104, 105, 106, 115, 116, 117, 118, 119, 120, 121, 122, 131, 132, 133, 134, 135,
    136, 137, 138, 146, 147, 148, 149, 150, 151, 152, 153, 154, 162, 163, 164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184,
    185, 186, 194, 195, 196, 197, 198, 199, 200, 201, 202, 210, 211, 212, 213, 214, 215, 216, 217, 218, 225, 226, 227, 228, 229, 230, 231, 232,
    233, 234, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 1, 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0,
    0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 17, 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1,
    2, 119, 0, 1, 2, 3, 17, 4, 5, 33, 49, 6, 18, 65, 81, 7, 97, 113, 19, 34, 50, 129, 8, 20, 66, 145, 161, 177,
    193, 9, 35, 51, 82, 240, 21, 98, 114, 209, 10, 22, 36, 52, 225, 37, 241, 23, 24, 25, 26, 38, 39, 40, 41, 42, 53, 54,
    55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83, 84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103, 104, 105, 106,
    115, 116, 117, 118, 119, 120, 121, 122, 130, 131, 132, 133, 134, 135, 136, 137, 138, 146, 147, 148, 149, 150, 151, 152, 153, 154, 162, 163,
    164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184, 185, 186, 194, 195, 196, 197, 198, 199, 200, 201, 202, 210, 211, 212,
    213, 214, 215, 216, 217, 218, 226, 227, 228, 229, 230, 231, 232, 233, 234, 242, 243, 244, 245, 246, 247, 248, 249, 250};

// Eight values of a row or of a column become frequencies. The results are not to the same scale: see begin().
void transform(float *d, int step) {
  float *const v[8] = {d, d + step, d + 2 * step, d + 3 * step, d + 4 * step, d + 5 * step, d + 6 * step, d + 7 * step};
  const float a0 = *v[0] + *v[7], b0 = *v[0] - *v[7], a1 = *v[1] + *v[6], b1 = *v[1] - *v[6];
  const float a2 = *v[2] + *v[5], b2 = *v[2] - *v[5], a3 = *v[3] + *v[4], b3 = *v[3] - *v[4];
  const float c0 = a0 + a3, c3 = a0 - a3, c1 = a1 + a2, c2 = a1 - a2;
  const float e = (c2 + c3) * 0.707106781f;
  *v[0] = c0 + c1, *v[4] = c0 - c1, *v[2] = c3 + e, *v[6] = c3 - e;
  const float f0 = b3 + b2, f1 = b2 + b1, f2 = b1 + b0;
  const float g5 = (f0 - f2) * 0.382683433f, g2 = f0 * 0.541196100f + g5, g4 = f2 * 1.306562965f + g5, g3 = f1 * 0.707106781f;
  const float h1 = b0 + g3, h3 = b0 - g3;
  *v[5] = h3 + g2, *v[3] = h3 - g2, *v[1] = h1 + g4, *v[7] = h1 - g4;
}

} // namespace

void write_turn(uint8_t orientation, uint8_t (&block)[kTurnBytes]) {
  const uint8_t data[kTurnBytes] = {0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0,           42, 0, 0, 0, 8,
                                    0,    1,    1, 18, 0,   3,   0,   0,   0, 1, 0,   orientation, 0,  0,  0, 0, 0, 0};
  std::memcpy(block, data, sizeof(data));
}

void JpegWriter::put(uint8_t value) {
  if (used_ < file_.size())
    file_[used_++] = value;
  else
    full_ = true;
}

void JpegWriter::put_word(int value) {
  put(uint8_t(value >> 8));
  put(uint8_t(value));
}

void JpegWriter::put_bits(uint32_t value, int count) {
  bits_ = bits_ << count | (value & ((1u << count) - 1));
  for (bit_count_ += count; bit_count_ >= 8; bit_count_ -= 8) {
    const uint8_t byte = uint8_t(bits_ >> (bit_count_ - 8));
    put(byte);
    if (byte == 0xFF) // otherwise it would look like the start of a segment
      put(0);
  }
}

Status JpegWriter::begin(Size size, uint8_t orientation, int quality) {
  used_ = 0, y_ = 0, full_ = false, bits_ = 0, bit_count_ = 0;
  last_[0] = last_[1] = last_[2] = 0;
  size_ = size;
  if (size.w <= 0 || size.h <= 0 || size.w > 0xFFFF || size.h > 0xFFFF || quality < 1 || quality > 100)
    return Status::BadArgument;
  columns_ = (size.w + 15) / 16 * 16;
  const size_t pixels = size_t(columns_) * size_t((size.h + 15) / 16 * 16);
  // At quality 85 a photo takes a fifth of this; if something does not fit, finish() tells.
  if (!file_.resize(pixels * 3 / 2 + 1024) || !luma_.resize(size_t(columns_) * kStrip) || !chroma_.resize(size_t(columns_) * kStrip / 2))
    return Status::OutOfMemory;

  put_word(0xFFD8);
  uint8_t turn[kTurnBytes];
  write_turn(orientation, turn);
  for (const uint8_t byte : turn)
    put(byte);

  put_word(0xFFDB);
  put_word(2 + 2 * 65);
  constexpr float kScale[8] = {1.0f, 1.387039845f, 1.306562965f, 1.175875602f, 1.0f, 0.785694958f, 0.541196100f, 0.275899379f};
  const int percent = quality < 50 ? 5000 / quality : 200 - 2 * quality;
  for (int table = 0; table < 2; table++) {
    put(uint8_t(table));
    for (int i = 0; i < 64; i++) {
      const int wanted = (kRounding[table][i] * percent + 50) / 100, value = wanted < 1 ? 1 : (wanted > 255 ? 255 : wanted);
      const int place = kZigzag[i];
      put(uint8_t(value));
      scale_[table][place] = 1.0f / (float(value) * kScale[place / 8] * kScale[place % 8] * 8.0f);
    }
  }

  put_word(0xFFC0);
  put_word(8 + 3 * 3);
  put(8);
  put_word(size.h);
  put_word(size.w);
  for (const int byte : {3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1}) // three parts; the first one has twice the pixels
    put(uint8_t(byte));

  put_word(0xFFC4);
  put_word(2 + int(sizeof(kCodes)));
  const uint8_t *table = kCodes;
  for (auto &codes : codes_) {
    const uint8_t *meaning = table + 17;
    std::memset(codes, 0, sizeof(codes));
    int code = 0;
    for (int length = 1; length <= 16; length++, code <<= 1)
      for (int i = 0; i < table[length]; i++)
        codes[*meaning++] = {uint16_t(code++), uint8_t(length)};
    table = meaning;
  }
  for (const uint8_t byte : kCodes)
    put(byte);

  put_word(0xFFDA);
  put_word(6 + 2 * 3);
  for (const int byte : {3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0})
    put(uint8_t(byte));
  return Status::Ok;
}

void JpegWriter::push(const uint8_t *rgb) {
  if (y_ >= size_.h || !luma_.size())
    return;
  const int line = y_ % kStrip;
  int16_t *luma = luma_.data() + size_t(line) * columns_;
  int32_t *blue = chroma_.data() + size_t(line / 2) * (columns_ / 2), *red = blue + chroma_.size() / 2;
  for (int x = 0; x < columns_; x++) {
    const int r = rgb[0], g = rgb[1], b = rgb[2];
    if (x < size_.w - 1) // the last pixel is repeated up to the end of the block
      rgb += 3;
    luma[x] = int16_t(((19595 * r + 38470 * g + 7471 * b + 32768) >> 16) - 128);
    blue[x / 2] += 32768 * b - 11059 * r - 21709 * g;
    red[x / 2] += 32768 * r - 27439 * g - 5329 * b;
  }
  y_++;
  if (line % 2 == 0 && y_ == size_.h) // the row that would complete the pair does not exist
    for (int x = 0; x < columns_ / 2; x++)
      blue[x] *= 2, red[x] *= 2;
  if (line == kStrip - 1 || y_ == size_.h) {
    for (int i = line + 1; i < kStrip; i++)
      std::memcpy(luma_.data() + size_t(i) * columns_, luma, size_t(columns_) * sizeof(*luma));
    for (int i = line / 2 + 1; i < kStrip / 2; i++)
      for (int32_t *part : {chroma_.data(), chroma_.data() + chroma_.size() / 2})
        std::memcpy(part + size_t(i) * (columns_ / 2), part + size_t(line / 2) * (columns_ / 2), size_t(columns_ / 2) * sizeof(*part));
    encode_strip();
  }
}

void JpegWriter::encode_strip() {
  float values[64];
  for (int left = 0; left < columns_; left += 16) {
    for (int block = 0; block < 4; block++) {
      const int16_t *from = luma_.data() + size_t(block / 2 * 8) * columns_ + left + block % 2 * 8;
      for (int i = 0; i < 64; i++)
        values[i] = from[size_t(i / 8) * columns_ + i % 8];
      encode_block(values, 0, last_[0]);
    }
    for (int part = 1; part <= 2; part++) {
      const int32_t *from = chroma_.data() + (part - 1) * (chroma_.size() / 2) + left / 2;
      for (int i = 0; i < 64; i++)
        values[i] = float(from[size_t(i / 8) * (columns_ / 2) + i % 8]) * (1.0f / (4 * 65536));
      encode_block(values, 1, last_[part]);
    }
  }
  std::memset(chroma_.data(), 0, chroma_.size() * sizeof(int32_t));
}

void JpegWriter::encode_block(float *values, int part, int &last) {
  for (int i = 0; i < 8; i++)
    transform(values + i * 8, 1);
  for (int i = 0; i < 8; i++)
    transform(values + i, 8);

  // A number is the count of its bits, as a code, followed by the bits. Negative ones are written minus one.
  const auto put_number = [this](const Code *codes, int zeros, int value) {
    int count = 0;
    for (int left = value < 0 ? -value : value; left; left >>= 1)
      count++;
    const Code &code = codes[zeros << 4 | count];
    put_bits(code.bits, code.length);
    if (count)
      put_bits(uint32_t(value < 0 ? value - 1 : value), count);
  };
  const Code *averages = codes_[part * 2], *rest = codes_[part * 2 + 1];
  int zeros = 0;
  for (int i = 0; i < 64; i++) {
    const int place = kZigzag[i];
    const float exact = values[place] * scale_[part][place];
    const int value = int(exact < 0 ? exact - 0.5f : exact + 0.5f);
    if (i == 0) {
      put_number(averages, 0, value - last);
      last = value;
    } else if (value == 0) {
      zeros++;
    } else {
      for (; zeros > 15; zeros -= 16)
        put_bits(rest[0xF0].bits, rest[0xF0].length); // sixteen zeros
      put_number(rest, zeros, value);
      zeros = 0;
    }
  }
  if (zeros)
    put_bits(rest[0].bits, rest[0].length); // nothing else in this block
}

Status JpegWriter::finish() {
  if (y_ != size_.h)
    return Status::BadPhoto;
  if (bit_count_)
    put_bits(0x7F, 8 - bit_count_); // ones up to the end of the byte
  put_word(0xFFD9);
  return full_ ? Status::OutOfMemory : Status::Ok;
}

} // namespace pf
