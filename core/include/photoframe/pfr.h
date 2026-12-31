// Formato .pfr1: legge le versioni 1 e 2, scrive la 2. Descrizione in docs/PFR_FORMAT.md.
#pragma once
#include "photoframe/frame.h"

namespace pf {

constexpr uint32_t kPfrMagic = 0x50465231; // little-endian
constexpr size_t kPfrV1HeaderSize = 21;
constexpr size_t kPfrV2HeaderSize = 32;
constexpr size_t kPfrTrailerSize = 4; // CRC32 dei pixel

struct PfrHeader {
  uint8_t version = 2;
  uint16_t header_len = kPfrV2HeaderSize;
  uint16_t width = 0, height = 0; // ordine nativo del pannello
  uint8_t rotation = 0;           // quarti di giro per chi guarda
  ColorMode mode = ColorMode::SixColor;
  PixelFormat format = PixelFormat::Color4;
  uint32_t payload_len = 0;

  size_t file_size() const { return header_len + size_t(payload_len) + kPfrTrailerSize; }
  bool fits(const Panel &panel) const { return width == panel.width && height == panel.height && mode == panel.mode; }
};

uint32_t crc32(const uint8_t *data, size_t len, uint32_t previous = 0);

PfrHeader pfr_header_for(const Frame &frame, uint8_t rotation);
void pfr_write_header(const PfrHeader &header, uint8_t out[kPfrV2HeaderSize]);

// File completo in out: header, pixel e CRC. false se manca memoria.
bool pfr_encode(const Frame &frame, const PfrHeader &header, Buffer<uint8_t> &out);

// Legge e verifica l'header. Bastano i primi 32 byte del file.
Status pfr_read_header(const uint8_t *data, size_t len, PfrHeader &header);

// Lettura a blocchi di qualsiasi dimensione, senza tenere il file in memoria. I pixel v1 vengono compattati al volo.
class PfrReader {
public:
  // Se panel non è nullptr rifiuta le immagini fatte per un altro pannello.
  explicit PfrReader(Frame &frame, const Panel *panel = nullptr) : frame_(frame), panel_(panel) {}
  Status feed(const uint8_t *data, size_t len);
  Status finish() const; // da chiamare a file finito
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

} // namespace pf
