#include "storage/sectors.h"
#include "hardware.h"

#if HAS_CARD
#include <Arduino.h>
#include <esp_vfs_fat.h>
#include <diskio_impl.h>
#include <diskio_sdmmc.h> // after the other ones, which it needs

namespace sectors {

static constexpr size_t kBytes = 512;
static constexpr uint32_t kLines = 512; // 256 KB: folders with more than a thousand photos
static constexpr uint32_t kAhead = 8;   // read together when they are asked for in order, as in a folder
static constexpr uint32_t kNone = UINT32_MAX;

static sdmmc_card_t *card = nullptr;
static uint8_t *lines = nullptr, *block = nullptr; // the block is in internal memory, for the DMA
static uint32_t *kept = nullptr;                   // which sector is in each line
static uint32_t last = kNone;                      // the one asked for before

static uint8_t *line(uint32_t sector) { return lines + sector % kLines * kBytes; }

static DSTATUS status(unsigned char) { return 0; }

static DRESULT read(unsigned char, unsigned char *to, uint32_t sector, unsigned count) {
  if (count != 1) // a photo: it goes straight where it is needed
    return sdmmc_read_sectors(card, to, sector, count) == ESP_OK ? RES_OK : RES_ERROR;
  const bool in_order = sector == last + 1;
  last = sector;
  if (kept[sector % kLines] != sector) {
    const uint32_t some = in_order && sector + kAhead <= uint32_t(card->csd.capacity) ? kAhead : 1;
    if (sdmmc_read_sectors(card, block, sector, some) != ESP_OK)
      return sdmmc_read_sectors(card, to, sector, 1) == ESP_OK ? RES_OK : RES_ERROR;
    for (uint32_t i = 0; i < some; i++) {
      memcpy(line(sector + i), block + i * kBytes, kBytes);
      kept[(sector + i) % kLines] = sector + i;
    }
  }
  memcpy(to, line(sector), kBytes);
  return RES_OK;
}

static DRESULT write(unsigned char, const unsigned char *from, uint32_t sector, unsigned count) {
  const bool ok = sdmmc_write_sectors(card, from, sector, count) == ESP_OK;
  for (unsigned i = 0; i < count; i++) {
    if (kept[(sector + i) % kLines] != sector + i)
      continue;
    if (ok)
      memcpy(line(sector + i), from + i * kBytes, kBytes);
    else
      kept[(sector + i) % kLines] = kNone; // nobody knows what is there now
  }
  return ok ? RES_OK : RES_ERROR;
}

static DRESULT control(unsigned char, unsigned char command, void *value) {
  switch (command) {
  case CTRL_SYNC: return RES_OK;
  case GET_SECTOR_COUNT: *static_cast<DWORD *>(value) = card->csd.capacity; return RES_OK;
  case GET_SECTOR_SIZE: *static_cast<WORD *>(value) = card->csd.sector_size; return RES_OK;
  default: return RES_ERROR;
  }
}

void attach(sdmmc_card_t *mounted) {
  if (mounted->csd.sector_size != int(kBytes))
    return;
  lines = static_cast<uint8_t *>(heap_caps_malloc(kLines * kBytes, MALLOC_CAP_SPIRAM));
  kept = static_cast<uint32_t *>(heap_caps_malloc(kLines * sizeof(uint32_t), MALLOC_CAP_SPIRAM));
  block = static_cast<uint8_t *>(heap_caps_malloc(kAhead * kBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (!lines || !kept || !block)
    return detach();
  memset(kept, 0xFF, kLines * sizeof(uint32_t));
  card = mounted, last = kNone;
  const ff_diskio_impl_t driver = {status, status, read, write, control};
  ff_diskio_register(ff_diskio_get_pdrv_card(mounted), &driver); // it takes the place of the usual one, until it is unmounted
}

void detach() {
  card = nullptr;
  heap_caps_free(lines), heap_caps_free(kept), heap_caps_free(block);
  lines = block = nullptr, kept = nullptr;
}

} // namespace sectors
#endif
