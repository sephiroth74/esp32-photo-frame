#include "photoframe/pfr.h"
#include <cstring>

namespace pf {

static uint16_t get16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t(get16(p + 2)) << 16); }
static void put16(uint8_t *p, uint16_t v) {
  p[0] = v & 0xFF;
  p[1] = v >> 8;
}
static void put32(uint8_t *p, uint32_t v) {
  put16(p, v & 0xFFFF);
  put16(p + 2, v >> 16);
}

uint32_t crc32(const uint8_t *data, size_t len, uint32_t previous) {
  // 4-bit table: 64 bytes instead of 1 KB.
  static const uint32_t table[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
                                     0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
                                     0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  uint32_t crc = ~previous;
  for (size_t i = 0; i < len; i++) {
    crc = table[(crc ^ data[i]) & 0x0F] ^ (crc >> 4);
    crc = table[(crc ^ (data[i] >> 4)) & 0x0F] ^ (crc >> 4);
  }
  return ~crc;
}

PfrHeader pfr_header_for(const Frame &frame, uint8_t rotation) {
  PfrHeader h;
  h.width = frame.width();
  h.height = frame.height();
  h.rotation = rotation & 3;
  h.format = frame.format();
  h.mode = h.format == PixelFormat::Color4 ? ColorMode::SixColor : ColorMode::BlackWhite;
  h.payload_len = frame.bytes();
  return h;
}

void pfr_write_header(const PfrHeader &h, uint8_t out[kPfrV2HeaderSize]) {
  std::memset(out, 0, kPfrV2HeaderSize);
  put32(out, kPfrMagic);
  out[4] = 2;
  put16(out + 5, kPfrV2HeaderSize);
  put16(out + 7, h.width);
  put16(out + 9, h.height);
  out[11] = h.rotation;
  out[12] = uint8_t(h.mode);
  put32(out + 13, h.payload_len);
  out[17] = uint8_t(h.format);
  out[18] = h.drawn;
  put32(out + 19, h.origin);
  put16(out + 23, h.details_len);
  put16(out + 25, h.thumbnail_len);
  // 27 = reserved
  put32(out + 28, crc32(out, 28));
}

// ---- Details ----

bool PfrDetails::add(const char *file, const Date &taken) {
  if (count == 2)
    return false;
  Photo &photo = photos[count++];
  size_t length = std::strlen(file);
  if (length > Photo::kMostName) // not in the middle of a letter
    for (length = Photo::kMostName; length > 0 && (file[length] & 0xC0) == 0x80;)
      length--;
  std::memcpy(photo.file, file, length);
  photo.file[length] = 0;
  photo.taken = {taken.year, taken.month, taken.day, 0};
  return true;
}

// How many photos; for each one year, month, day, length of the name, name; at the end the CRC32 of everything before it.
static size_t write_details(const PfrDetails &details, uint8_t out[PfrDetails::kMostBytes]) {
  if (!details.count)
    return 0;
  size_t at = 0;
  out[at++] = uint8_t(details.count);
  for (int i = 0; i < details.count; i++) {
    const PfrDetails::Photo &photo = details.photos[i];
    const size_t length = std::strlen(photo.file);
    put16(out + at, uint16_t(photo.taken.year));
    out[at + 2] = uint8_t(photo.taken.month);
    out[at + 3] = uint8_t(photo.taken.day);
    out[at + 4] = uint8_t(length);
    std::memcpy(out + at + 5, photo.file, length);
    at += 5 + length;
  }
  put32(out + at, crc32(out, at));
  return at + 4;
}

static bool read_details(const uint8_t *data, size_t len, PfrDetails &details) {
  if (len < 5 || data[0] < 1 || data[0] > 2 || crc32(data, len - 4) != get32(data + len - 4))
    return false;
  const size_t end = len - 4;
  size_t at = 1;
  for (int i = 0; i < data[0]; i++) {
    if (at + 5 > end || at + 5 + data[at + 4] > end)
      return false;
    char name[PfrDetails::Photo::kMostName + 1];
    std::memcpy(name, data + at + 5, data[at + 4]);
    name[data[at + 4]] = 0;
    details.add(name, {get16(data + at), data[at + 2], data[at + 3], 0});
    at += 5 + data[at + 4];
  }
  return true;
}

bool pfr_encode(const Frame &frame, const PfrHeader &header, Buffer<uint8_t> &out, const PfrDetails &details,
                const PfrThumbnail &thumbnail) {
  uint8_t last[PfrDetails::kMostBytes];
  PfrHeader complete = header;
  complete.details_len = uint16_t(write_details(details, last));
  complete.thumbnail_len = thumbnail.bytes <= UINT16_MAX ? uint16_t(thumbnail.bytes) : 0;
  const size_t size = complete.file_size();
  if (!out.resize(size + complete.details_len + complete.thumbnail_len))
    return false;
  pfr_write_header(complete, out.data());
  std::memcpy(out.data() + kPfrV2HeaderSize, frame.data(), frame.bytes());
  put32(out.data() + kPfrV2HeaderSize + frame.bytes(), crc32(frame.data(), frame.bytes()));
  std::memcpy(out.data() + size, last, complete.details_len);
  if (complete.thumbnail_len)
    std::memcpy(out.data() + size + complete.details_len, thumbnail.data, complete.thumbnail_len);
  return true;
}

Status pfr_read_info(Reader &file, PfrHeader &header, PfrDetails &details) {
  uint8_t start[kPfrV2HeaderSize];
  details = {};
  if (!file.seek(0))
    return Status::ReadFailed;
  const size_t count = file.read(start, sizeof(start));
  const Status status = file.failed() ? Status::ReadFailed : pfr_read_header(start, count, header);
  if (status != Status::Ok || !header.details_len || header.details_len > PfrDetails::kMostBytes)
    return status;
  uint8_t last[PfrDetails::kMostBytes];
  if (!file.seek(header.file_size()) || file.read(last, header.details_len) != header.details_len ||
      !read_details(last, header.details_len, details))
    details = {};
  return Status::Ok;
}

bool pfr_read_thumbnail(Reader &file, const PfrHeader &header, Buffer<uint8_t> &jpeg) {
  const size_t start = header.file_size() + header.details_len, bytes = header.thumbnail_len;
  const bool there = bytes > 4 && start + bytes <= file.size() && jpeg.resize(bytes) && file.seek(start) &&
                     file.read(jpeg.data(), bytes) == bytes && jpeg[0] == 0xFF && jpeg[1] == 0xD8;
  return there || (jpeg.resize(0), false);
}

// ---- Header ----

Status pfr_read_header(const uint8_t *data, size_t len, PfrHeader &h) {
  if (len < 7)
    return Status::Truncated;
  if (get32(data) != kPfrMagic)
    return Status::BadMagic;
  h.version = data[4];
  if (h.version != 1 && h.version != 2)
    return Status::BadVersion;
  h.header_len = get16(data + 5);
  if (h.header_len != (h.version == 1 ? kPfrV1HeaderSize : kPfrV2HeaderSize))
    return Status::BadHeader;
  if (len < h.header_len)
    return Status::Truncated;
  if (crc32(data, h.header_len - 4) != get32(data + h.header_len - 4))
    return Status::BadHeaderCrc;

  h.width = get16(data + 7);
  h.height = get16(data + 9);
  h.rotation = data[11];
  h.payload_len = get32(data + 13);
  h.origin = h.version == 1 ? 0 : get32(data + 19);
  h.drawn = h.version == 1 ? 0 : data[18] & (kDateDrawn | kNameDrawn);
  h.details_len = h.version == 1 ? 0 : get16(data + 23);
  h.thumbnail_len = h.version == 1 ? 0 : get16(data + 25);
  if (h.width == 0 || h.height == 0 || h.rotation > 3 || data[12] > 1)
    return Status::BadHeader;
  h.mode = ColorMode(data[12]);
  h.format = pixel_format(h.mode);
  if (h.version == 2 && data[17] != uint8_t(h.format))
    return Status::BadHeader;

  const size_t expected = h.version == 1 ? size_t(h.width) * h.height : Frame::stride_for(h.width, h.format) * h.height;
  return h.payload_len == expected ? Status::Ok : Status::BadHeader;
}

// Pixel values in version 1.
static int ink_from_v1(uint8_t value) {
  switch (value) {
  case 0x00: return kBlack;
  case 0xFF: return kWhite;
  case 0xFC: return kYellow;
  case 0xE0: return kRed;
  case 0x03: return kBlue;
  case 0x1C: return kGreen;
  default: return -1;
  }
}

static bool valid_ink(uint8_t ink) { return ink <= kRed || ink == kBlue || ink == kGreen; }

Status PfrReader::payload(const uint8_t *data, size_t len) {
  size_t offset = received_ - header_.header_len;
  crc_ = crc32(data, len, crc_);
  if (header_.version == 1) {
    for (size_t i = 0; i < len; i++, offset++) {
      const int ink = ink_from_v1(data[i]);
      if (ink < 0 || (header_.mode == ColorMode::BlackWhite && ink > kWhite))
        return Status::BadPixel;
      frame_.set(offset % header_.width, offset / header_.width, ink);
    }
    return Status::Ok;
  }
  if (header_.format == PixelFormat::Color4)
    for (size_t i = 0; i < len; i++)
      if (!valid_ink(data[i] >> 4) || !valid_ink(data[i] & 0x0F))
        return Status::BadPixel;
  std::memcpy(frame_.data() + offset, data, len);
  return Status::Ok;
}

Status PfrReader::feed(const uint8_t *data, size_t len) {
  while (len > 0 && error_ == Status::Ok) {
    size_t used = 0;
    if (!header_ok_) {
      // First 7 bytes to learn the version, then the rest of the header.
      const size_t need = received_ < 7 ? 7 : (head_[4] == 1 ? kPfrV1HeaderSize : kPfrV2HeaderSize);
      used = need - received_ < len ? need - received_ : len;
      std::memcpy(head_ + received_, data, used);
      received_ += used;
      if (received_ < 7)
        return Status::Ok;
      const Status status = pfr_read_header(head_, received_, header_);
      if (status == Status::Ok) {
        if (panel_ && !header_.fits(*panel_))
          return error_ = Status::WrongPanel;
        error_ = frame_.create(header_.width, header_.height, header_.format);
        header_ok_ = true;
      } else if (status != Status::Truncated) {
        error_ = status;
      }
    } else {
      const size_t payload_end = header_.header_len + size_t(header_.payload_len);
      if (received_ < payload_end) {
        used = payload_end - received_ < len ? payload_end - received_ : len;
        error_ = payload(data, used);
      } else if (received_ < header_.file_size()) {
        expected_crc_ |= uint32_t(*data) << (8 * (received_ - payload_end));
        used = 1;
      } else {
        return Status::Ok; // extra bytes after the end: ignored, as in version 1
      }
      received_ += used;
    }
    data += used;
    len -= used;
  }
  return error_;
}

Status PfrReader::finish() const {
  if (error_ != Status::Ok)
    return error_;
  if (!header_ok_ || received_ < header_.file_size())
    return Status::Truncated;
  return crc_ == expected_crc_ ? Status::Ok : Status::BadPayloadCrc;
}

Status pfr_load(Reader &file, const Panel &panel, uint32_t origin, Frame &frame) {
  PfrReader pfr(frame, &panel);
  Buffer<uint8_t> block;
  if (!block.resize(4096))
    return Status::OutOfMemory;
  bool first = true;
  while (const size_t count = file.read(block.data(), block.size())) {
    const Status status = pfr.feed(block.data(), count);
    if (status != Status::Ok)
      return status;
    if (first && origin && pfr.header().origin != origin)
      return Status::BadHeader;
    first = false;
  }
  return file.failed() ? Status::ReadFailed : pfr.finish();
}

bool pfr_save(const char *temporary, const char *path, const Frame &frame, const PfrHeader &header) {
  uint8_t start[kPfrV2HeaderSize], end[kPfrTrailerSize];
  PfrHeader plain = header;
  plain.details_len = plain.thumbnail_len = 0;
  pfr_write_header(plain, start);
  put32(end, crc32(frame.data(), frame.bytes()));
  const FilePart parts[] = {{start, sizeof(start)}, {frame.data(), frame.bytes()}, {end, sizeof(end)}};
  return write_file(temporary, path, parts, 3);
}

} // namespace pf
