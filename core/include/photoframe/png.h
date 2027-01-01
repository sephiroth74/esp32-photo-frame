// PNG pictures, like screenshots and scans. They are read from top to bottom, keeping only two rows and the last 32 KB.
// Transparent parts become white. Interlaced files are not read: the whole picture would have to stay in memory.
#pragma once
#include "photoframe/exif.h"
#include "photoframe/reader.h"
#include "photoframe/render.h"

namespace pf {

// From the first bytes, because names are often wrong. Goes back to the start of the file.
bool is_png(Reader &file);

class Png {
public:
  using Sink = void (*)(void *context, const uint8_t *rgb);

  // Reads up to the start of the picture.
  Status open(Reader &file);
  Size size() const { return size_; }
  uint8_t orientation() const { return exif_.orientation; } // 1..8
  Date taken() const { return exif_.taken; }

  // Reads the picture and sends its rows. Can be called once.
  Status decode(Sink sink, void *context);

private:
  static constexpr int kWindow = 32 * 1024; // how far back a repetition can start
  static constexpr int kQuickBits = 10;

  // The codes of one alphabet of Deflate.
  struct Codes {
    uint16_t quick[1 << kQuickBits]; // symbol << 4 | length for the short ones, 0 = longer code
    uint16_t count[16];              // codes of every length
    uint16_t symbols[288];           // in the order of their codes
    bool build(const uint8_t *lengths, int symbol_count);
  };

  Status read_header(const uint8_t *data);
  Status read_small(uint32_t length, const uint8_t *type, uint8_t *to, size_t most);
  bool end_chunk();
  bool refill();

  void need(int count);
  uint32_t bits(int count);
  int symbol(const Codes &codes);
  bool inflate();
  bool stored_block();
  bool read_codes();
  bool coded_block();
  bool put(uint8_t value);
  bool take(const uint8_t *data, size_t count);

  bool finish_row();
  void convert_row(const uint8_t *row);

  Reader *file_ = nullptr;
  Sink sink_ = nullptr;
  void *context_ = nullptr;

  Size size_;
  int depth_ = 0, color_ = 0, channels_ = 0;
  ExifInfo exif_;
  uint8_t palette_[256][3] = {};
  int palette_size_ = 0;
  bool has_key_ = false; // one color is transparent
  uint16_t key_[3] = {};

  uint32_t chunk_left_ = 0, chunk_crc_ = 0;
  uint8_t input_[1024];
  size_t input_at_ = 0, input_size_ = 0;
  uint32_t bits_ = 0; // the next one is the lowest
  int bit_count_ = 0, invented_ = 0; // invented: zeros added after the end of the data
  bool ended_ = false, truncated_ = false, wrong_ = false;

  Buffer<Codes> codes_; // letters and lengths, distances
  Buffer<uint8_t> window_;
  int window_at_ = 0;
  bool window_full_ = false;

  Buffer<uint8_t> rows_, rgb_;
  uint8_t *row_ = nullptr, *above_ = nullptr; // each one starts with the byte of the filter
  size_t row_bytes_ = 0, row_at_ = 0;
  int y_ = 0;
};

// From the file to the frame, like Renderer. The orientation written in the picture replaces options.exif.
Status render_png(Reader &file, const Panel &panel, RenderOptions options, Frame &frame);

} // namespace pf
