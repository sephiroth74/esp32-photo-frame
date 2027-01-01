// Keeps in PSRAM the parts of the card that are read one sector at a time: folders and the table of the files. To open a file
// its folder is read from the start, and with hundreds of photos in a folder this took longer than reading the photo.
#pragma once
#include <sdmmc_cmd.h>

namespace sectors {

void attach(sdmmc_card_t *card); // after mounting it. Without enough memory the card works as usual
void detach();                   // after unmounting it: another card may come

} // namespace sectors
