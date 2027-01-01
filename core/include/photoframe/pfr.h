// .pfr1 format: reads versions 1 and 2, writes version 2. Described in docs/PFR_FORMAT.md.
#pragma once
#include "photoframe/frame.h"
#include "photoframe/label.h"
#include "photoframe/reader.h"

namespace pf {

constexpr uint32_t kPfrMagic = 0x50465231; // little-endian
constexpr size_t kPfrV1HeaderSize = 21;
constexpr size_t kPfrV2HeaderSize = 32;
constexpr size_t kPfrTrailerSize = 4; // CRC32 of the pixels

struct PfrHeader {
  uint8_t version = 2;
  uint16_t header_len = kPfrV2HeaderSize;
  uint16_t width = 0, height = 0; // native order of the panel
  uint8_t rotation = 0;           // quarter turns for the viewer
  ColorMode mode = ColorMode::SixColor;
  PixelFormat format = PixelFormat::Color4;
  uint32_t payload_len = 0;
  uint32_t origin = 0; // fingerprint of the photo it was made from and of how it was converted; 0 = unknown
  uint8_t drawn = 0;   // texts already written on the image: kDateDrawn, kNameDrawn
  // What follows file_size(): first the details, then the thumbnail. 0 = missing.
  uint16_t details_len = 0, thumbnail_len = 0;

  size_t file_size() const { return header_len + size_t(payload_len) + kPfrTrailerSize; }
  bool fits(const Panel &panel) const { return width == panel.width && height == panel.height && mode == panel.mode; }
};

// The photo that was converted, or the two of a pair: the frame writes their date and name.
struct PfrDetails {
  struct Photo {
    static constexpr size_t kMostName = 255; // bytes
    char file[kMostName + 1] = ""; // original name, without folders, UTF-8
    Date taken;                    // year 0 = unknown
    bool operator==(const Photo &o) const { return taken == o.taken && std::strcmp(file, o.file) == 0; }
  };
  Photo photos[2];
  int count = 0;
  static constexpr size_t kMostBytes = 1 + 2 * (5 + Photo::kMostName) + 4;

  bool add(const char *file, const Date &taken); // longer names are cut. false if there are already two
};

uint32_t crc32(const uint8_t *data, size_t len, uint32_t previous = 0);

PfrHeader pfr_header_for(const Frame &frame, uint8_t rotation);
void pfr_write_header(const PfrHeader &header, uint8_t out[kPfrV2HeaderSize]);

// A JPEG file of at most 64 KB, which pages and computers show in a list.
struct PfrThumbnail {
  const uint8_t *data = nullptr;
  size_t bytes = 0;
};

// Complete file in out: header, pixels, CRC, and then details and thumbnail if there are any. false if memory runs out.
bool pfr_encode(const Frame &frame, const PfrHeader &header, Buffer<uint8_t> &out, const PfrDetails &details = {},
                const PfrThumbnail &thumbnail = {});

// Reads and checks the header. The first 32 bytes of the file are enough.
Status pfr_read_header(const uint8_t *data, size_t len, PfrHeader &header);

// Reads in blocks of any size, without keeping the file in memory. v1 pixels are packed on the fly.
class PfrReader {
public:
  // If panel is not nullptr, images made for another panel are rejected.
  explicit PfrReader(Frame &frame, const Panel *panel = nullptr) : frame_(frame), panel_(panel) {}
  Status feed(const uint8_t *data, size_t len);
  Status finish() const; // call when the file is over
  const PfrHeader &header() const { return header_; }

private:
  Status payload(const uint8_t *data, size_t len);

  Frame &frame_;
  const Panel *panel_;
  PfrHeader header_;
  uint8_t head_[kPfrV2HeaderSize] = {};
  size_t received_ = 0;
  uint32_t crc_ = 0, expected_crc_ = 0;
  bool header_ok_ = false;
  Status error_ = Status::Ok;
};

// A whole file, in blocks. origin: what it must come from, 0 = anything.
Status pfr_load(Reader &file, const Panel &panel, uint32_t origin, Frame &frame);
// Only the header and the details, without the pixels. Files without details, or with damaged ones, have none: count is 0.
Status pfr_read_info(Reader &file, PfrHeader &header, PfrDetails &details);
// false if there is none.
bool pfr_read_thumbnail(Reader &file, const PfrHeader &header, Buffer<uint8_t> &jpeg);
// See write_file(): the whole file, or nothing.
bool pfr_save(const char *temporary, const char *path, const Frame &frame, const PfrHeader &header);

} // namespace pf
