#include "storage/card.h"
#include "hardware.h"
#include "storage/sectors.h"

#if HAS_CARD
#include <Arduino.h>
#include <atomic>
#include <driver/sdmmc_host.h>
#include <driver/sdspi_host.h>
#include <esp_vfs_fat.h>
#include <diskio_sdmmc.h> // after the other one, which it needs
#include <mutex>
#include <sdmmc_cmd.h>

namespace card {

static constexpr spi_host_device_t kSpi = SPI3_HOST; // the display uses the other one
static sdmmc_card_t *mounted = nullptr;
static bool over_sdmmc = false;
static std::timed_mutex turn;
static std::atomic<TaskHandle_t> user{nullptr};
static std::atomic<int> waiting{0};

static esp_vfs_fat_mount_config_t mount_options() {
  esp_vfs_fat_mount_config_t options = {};
  options.format_if_mount_failed = false;
  options.max_files = 4;
  return options;
}

static esp_err_t start_sdmmc() {
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.flags = SDMMC_HOST_FLAG_1BIT;
  host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.clk = gpio_num_t(PIN_SD_SCK), slot.cmd = gpio_num_t(PIN_SD_MOSI), slot.d0 = gpio_num_t(PIN_SD_MISO);
  slot.width = 1;
  slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
  const esp_vfs_fat_mount_config_t options = mount_options();
  return esp_vfs_fat_sdmmc_mount(kFolder, &host, &slot, &options, &mounted);
}

static esp_err_t start_spi() {
  spi_bus_config_t bus = {};
  bus.mosi_io_num = PIN_SD_MOSI, bus.miso_io_num = PIN_SD_MISO, bus.sclk_io_num = PIN_SD_SCK;
  bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 16 * 1024;
  esp_err_t error = spi_bus_initialize(kSpi, &bus, SPI_DMA_CH_AUTO);
  if (error != ESP_OK)
    return error;
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = kSpi;
  sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
  slot.host_id = kSpi;
  slot.gpio_cs = gpio_num_t(PIN_SD_CS);
  const esp_vfs_fat_mount_config_t options = mount_options();
  error = esp_vfs_fat_sdspi_mount(kFolder, &host, &slot, &options, &mounted);
  if (error != ESP_OK)
    spi_bus_free(kSpi);
  return error;
}

static State mount() {
  pinMode(PIN_SD_CS, INPUT_PULLUP); // low at the start would mean SPI
  esp_err_t error = start_sdmmc();
  over_sdmmc = error == ESP_OK;
  if (error != ESP_OK && error != ESP_FAIL) // ESP_FAIL: the card answers, but its content cannot be read
    error = start_spi();
  if (error == ESP_OK) {
    sectors::attach(mounted);
    return State::Ready;
  }
  mounted = nullptr;
  return error == ESP_FAIL ? State::Unreadable : State::Missing;
}

State start(uint32_t longest_ms) {
  const TaskHandle_t self = xTaskGetCurrentTaskHandle();
  if (user == self)
    return State::Ready;
  waiting++;
  const bool mine = longest_ms == UINT32_MAX ? (turn.lock(), true) : turn.try_lock_for(std::chrono::milliseconds(longest_ms));
  waiting--;
  if (!mine)
    return State::Busy;
  const State state = mount();
  if (state == State::Ready)
    user = self;
  else
    turn.unlock();
  return state;
}

void stop() {
  if (user != xTaskGetCurrentTaskHandle())
    return;
  esp_vfs_fat_sdcard_unmount(kFolder, mounted);
  sectors::detach();
  mounted = nullptr;
  if (!over_sdmmc)
    spi_bus_free(kSpi);
  user = nullptr;
  turn.unlock();
}

bool wanted() { return waiting > 0; }

static FATFS *file_system(DWORD *clusters) {
  const char drive[] = {char('0' + ff_diskio_get_pdrv_card(mounted)), ':', 0};
  FATFS *found = nullptr;
  return f_getfree(drive, clusters, &found) == FR_OK ? found : nullptr;
}

Info info() {
  if (!mounted)
    return {};
  const uint32_t megabytes = uint32_t(uint64_t(mounted->csd.capacity) * mounted->csd.sector_size / 1048576);
  const char *type = mounted->is_mmc ? "MMC" : !(mounted->ocr & SD_OCR_SDHC_CAP) ? "SDSC" : megabytes > 32 * 1024 ? "SDXC" : "SDHC";
  DWORD clusters;
  const FATFS *system = file_system(&clusters);
  const char *format = !system ? "?" : system->fs_type == FS_EXFAT ? "exFAT" : system->fs_type == FS_FAT32 ? "FAT32" : "FAT16";
  return {over_sdmmc, mounted->real_freq_khz, megabytes, type, format};
}

uint64_t room() {
  DWORD clusters = 0;
  const FATFS *system = mounted ? file_system(&clusters) : nullptr;
  return system ? uint64_t(clusters) * system->csize * mounted->csd.sector_size : 0;
}

} // namespace card

#else

namespace card {
State start(uint32_t) { return State::Missing; }
void stop() {}
bool wanted() { return false; }
Info info() { return {}; }
uint64_t room() { return 0; }
} // namespace card

#endif
