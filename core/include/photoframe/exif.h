// Le due informazioni EXIF che servono: come raddrizzare la foto e quando è stata scattata.
#pragma once
#include "photoframe/base.h"

namespace pf {

struct ExifInfo {
  uint8_t orientation = 1;         // 1..8
  int year = 0, month = 0, day = 0; // 0 = data sconosciuta
};

// data: l'inizio di un file JPEG. L'EXIF sta nei primi 64 KB. Dati assenti o rovinati lasciano i valori predefiniti.
ExifInfo read_exif(const uint8_t *data, size_t len);

} // namespace pf
