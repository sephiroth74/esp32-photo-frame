// Progressive JPEG photos, like those sent by WhatsApp. They arrive as a rough picture refined over the whole file, so the
// picture must stay in memory until the end: only the part inside the crop is kept, with no more detail than needed.
#pragma once
#include "photoframe/render.h"

namespace pf {

// Reads the file from start to end. It returns fewer bytes than requested only when the file ends.
using ReadFn = size_t (*)(void *context, uint8_t *to, size_t bytes);

class ProgressiveJpeg {
public:
  using Sink = void (*)(void *context, const uint8_t *rgb);

  // Reads up to the start of the picture. UnsupportedPhoto if the JPEG is not progressive.
  Status open(ReadFn read, void *context);
  Size size() const { return size_; }
  uint8_t orientation() const { return orientation_; } // EXIF, 1..8

  // Size of the photo when every 8x8 block becomes detail x detail pixels, with detail from 1 to 8.
  Size scaled(int detail) const { return {(size_.w * detail + 7) / 8, (size_.h * detail + 7) / 8}; }

  // Takes the memory for a part of the scaled photo. After OutOfMemory it can be called again, asking for less.
  Status reserve(int detail, Rect crop);
  // Reads the rest of the file, then sends the rows from the first to the last of the crop, as wide as the scaled photo:
  // only the pixels inside the crop have a meaning. Can be called once.
  Status decode(Sink sink, void *context);

private:
  static constexpr int kLookBits = 9;
  static constexpr int kMostParts = 3;

  struct Huffman {
    uint8_t look_length[1 << kLookBits], look_value[1 << kLookBits]; // short codes, found at once; length 0 = longer code
    int32_t last_code[17], offset[17];
    uint8_t values[256];
    bool known;
  };

  // Brightness or one of the two colors. Positions are in blocks.
  struct Part {
    int id, h, v, quant_index;
    int columns, rows;           // stored in the file when all the parts are mixed
    int own_columns, own_rows;   // stored in the file when this part is alone
    int first_x, first_y, kept_columns, kept_rows; // inside the crop
    int last_dc;
    int32_t quant[64]; // in the order of the kept coefficients
    bool quant_known;
    Buffer<uint64_t> filled; // for every block, the coefficients that are not zero, in file order
    Buffer<int16_t> kept;    // detail x detail coefficients for every block inside the crop
  };

  struct Scan {
    int count, part[kMostParts], dc[kMostParts], ac;
    int from, to, high, low;
  };

  int byte();
  int word();
  Status next_marker(int &marker);
  Status read_tables(int marker);
  Status read_exif_segment(int length);
  Status read_frame(int length);
  Status read_scan();
  bool skip(int length);

  void fill();
  int bits(int count);
  int symbol(const Huffman &table);
  bool restart();

  void decode_block(const Scan &scan, int index, int x, int y);
  void first_dc(const Scan &scan, int index, int16_t *kept);
  void first_ac(const Scan &scan, uint64_t &filled, int16_t *kept);
  void refine_ac(const Scan &scan, uint64_t &filled, int16_t *kept);
  void draw_block(const Part &part, uint64_t filled, const int16_t *kept, uint8_t *out, int stride) const;
  Status draw(Sink sink, void *context);

  ReadFn read_ = nullptr;
  void *context_ = nullptr;
  uint8_t input_[1024];
  size_t input_at_ = 0, input_size_ = 0;
  bool ended_ = false;

  uint32_t bits_ = 0; // left aligned
  int bit_count_ = 0, invented_ = 0; // invented: zeros added after the end of the data
  int marker_ = 0;                   // met while reading the picture
  bool damaged_ = false;
  int run_ = 0; // blocks without other coefficients
  int restart_every_ = 0;

  Size size_;
  uint8_t orientation_ = 1;
  bool exif_known_ = false, plain_rgb_ = false;
  int parts_ = 0, most_h_ = 1, most_v_ = 1, detail_ = 0;
  Rect crop_;
  Part part_[kMostParts] = {};
  uint16_t quant_[4][64] = {};
  bool quant_known_[4] = {};
  Buffer<Huffman> tables_; // four for the averages, four for the rest
  int8_t slot_[64];        // place of a coefficient among the kept ones, -1 = not kept
  int32_t wave_[64];       // pixel, frequency
};

// From the file to the frame, like Renderer. The orientation written in the photo replaces options.exif.
// With little memory the photo loses some detail, up to half; OutOfMemory if it does not fit even so.
Status render_progressive(ReadFn read, void *context, const Panel &panel, RenderOptions options, Frame &frame);

} // namespace pf
