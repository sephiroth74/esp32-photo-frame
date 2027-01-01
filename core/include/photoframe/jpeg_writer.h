// Writes a JPEG file in memory, row by row, with the colors at half resolution. Small and simple rather than compact: it is
// meant for the copies that the pages show.
#pragma once
#include "photoframe/base.h"

namespace pf {

// The block of EXIF data that only says how to turn the photo, 1..8. It goes after the first two bytes of a JPEG file.
constexpr size_t kTurnBytes = 36;
void write_turn(uint8_t orientation, uint8_t (&block)[kTurnBytes]);

class JpegWriter {
public:
  // orientation: EXIF, 1..8: whoever opens the file has to turn it. quality: 1..100.
  Status begin(Size size, uint8_t orientation = 1, int quality = 85);
  void push(const uint8_t *rgb); // one row, from the top to the bottom
  Status finish();               // BadPhoto if some rows are missing
  const uint8_t *data() const { return file_.data(); }
  size_t bytes() const { return used_; }

private:
  struct Code {
    uint16_t bits;
    uint8_t length;
  };

  void put(uint8_t value);
  void put_word(int value);
  void put_bits(uint32_t value, int count);
  void encode_strip();
  void encode_block(float *values, int part, int &last);

  static constexpr int kStrip = 16; // rows of pixels encoded together

  Size size_;
  int columns_ = 0; // width rounded to whole blocks
  int y_ = 0;
  Buffer<uint8_t> file_;
  size_t used_ = 0;
  bool full_ = false;
  uint32_t bits_ = 0;
  int bit_count_ = 0;
  Buffer<int16_t> luma_;
  Buffer<int32_t> chroma_; // sums of four pixels: all those of Cb, then all those of Cr
  Code codes_[4][256];     // brightness: averages and the rest; colors: the same
  float scale_[2][64];     // brightness and colors, by rows
  int last_[3] = {};
};

} // namespace pf
