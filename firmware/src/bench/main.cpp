// Benchmark for the ProS3-D: how long a photo takes to convert on the board, how much memory it needs, and whether the
// result is the same as on a computer. It does not touch the display, and it only reads from the SD card.
#include "../../../core/tests/golden.h"
#include "photoframe/screens.h"
#include <Arduino.h>
#include <JPEGDEC.h>
#include <SD.h>
#include <SD_MMC.h>
#include <SPI.h>
#include <dirent.h>
#include <driver/sdspi_host.h>
#include <esp_heap_caps.h>
#include <esp_vfs_fat.h>
#include <fcntl.h>
#include <sdmmc_cmd.h>
#include <unistd.h>

using namespace pf;

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

constexpr int kDisplayPower = 17, kSdSck = 12, kSdMiso = 13, kSdMosi = 14, kSdCs = 15;

asm(".section .rodata.bench_photo\n.global bench_photo\n.global bench_photo_end\n.align 4\nbench_photo:\n.incbin \"" BENCH_PHOTO
    "\"\nbench_photo_end:\n.previous\n");
extern "C" const uint8_t bench_photo[], bench_photo_end[];

static String report;

static void say(const char *format, ...) {
  char line[160];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  Serial.println(line);
  report += line;
  report += '\n';
}

// Blocks up to this size go to internal memory, which is faster; the others to PSRAM.
static size_t internal_limit = 0;

static void *bench_alloc(size_t bytes) {
  void *block = bytes <= internal_limit ? heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : nullptr;
  return block ? block : heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
}

struct Timer {
  int64_t start = esp_timer_get_time();
  float ms() const { return (esp_timer_get_time() - start) / 1000.0f; }
};

// Rows of an artificial photo, prepared in advance so that they do not count in the measured time.
struct Rows {
  static constexpr int kCount = 8;
  Buffer<uint8_t> data;
  int width;
  explicit Rows(int width) : width(width) {
    data.resize(size_t(width) * 3 * kCount);
    uint32_t seed = 1;
    for (size_t i = 0; i < data.size(); i++) {
      seed = seed * 1664525u + 1013904223u;
      data[i] = uint8_t((i % (width * 3)) * 200 / (width * 3) + (seed >> 27));
    }
  }
  const uint8_t *row(int y) const { return data.data() + size_t(width) * 3 * (y % kCount); }
};

static void bench_golden() {
  int same = 0;
  const Timer timer;
  for (int i = 0; i < kGoldenCount; i++) {
    const uint32_t crc = golden_crc(kGolden[i]);
    if (crc == kGolden[i].crc)
      same++;
    else
      say("  DIFFERENT %s, method %d: 0x%08X instead of 0x%08X", kGolden[i].panel, int(kGolden[i].dither), unsigned(crc),
          unsigned(kGolden[i].crc));
  }
  say("same result as on a computer: %d of %d (%.1f s)", same, kGoldenCount, timer.ms() / 1000);
}

static void bench_convert(const char *panel_id, bool portrait, Size photo, Dither dither) {
  const Panel &panel = *find_panel(panel_id);
  RenderOptions options;
  options.rotation = rotation_for(panel, portrait);
  options.dither = dither;
  Rows rows(photo.w);
  Frame frame;
  Renderer renderer;
  memory_reset_peak();
  const size_t before = memory_in_use(), free_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (!rows.data.data() || frame.create(panel) != Status::Ok || renderer.begin(panel, photo, options, frame) != Status::Ok)
    return say("  %s %dx%d: not enough memory", panel_id, photo.w, photo.h);
  const Timer timer;
  for (int y = 0; y < photo.h; y++)
    renderer.push(rows.row(y));
  const float seconds = timer.ms() / 1000;
  const size_t internal = free_before - heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  say("  %-11s %-9s %4dx%-4d %-15s %6.2f s, %4u KB (%u internal)", panel_id, portrait ? "portrait" : "landscape", photo.w, photo.h,
      to_string(dither), seconds, unsigned((memory_peak() - before) / 1024), unsigned(internal / 1024));
}

// Collects the blocks given by the JPEG decoder into rows, and passes them on.
struct JpegRows {
  Renderer *renderer = nullptr;
  Buffer<uint8_t> strip;
  int width = 0, height = 0, last_rows = 0;
  static constexpr int kMaxRows = 16;

  static int draw(JPEGDRAW *block) {
    JpegRows &self = *static_cast<JpegRows *>(block->pUser);
    const auto *source = reinterpret_cast<const uint8_t *>(block->pPixels);
    const int columns = min(block->iWidthUsed, self.width - block->x), rows = min(block->iHeight, self.height - block->y);
    self.last_rows = rows;
    for (int y = 0; y < rows; y++) {
      const uint8_t *from = source + size_t(y) * block->iWidth * 4;
      uint8_t *to = self.strip.data() + (size_t(y) * self.width + block->x) * 3;
      for (int x = 0; x < columns; x++, from += 4, to += 3)
        to[0] = from[0], to[1] = from[1], to[2] = from[2];
    }
    if (self.renderer && block->x + columns >= self.width)
      for (int y = 0; y < rows; y++)
        self.renderer->push(self.strip.data() + size_t(y) * self.width * 3);
    return 1;
  }
};

static void bench_jpeg(int scale_flag, int divide, const char *panel_id) {
  auto *jpeg = static_cast<JPEGDEC *>(heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (!jpeg)
    return say("  not enough internal memory for the decoder (%u KB)", unsigned(sizeof(JPEGDEC) / 1024));
  new (jpeg) JPEGDEC();
  JpegRows rows;
  Frame frame;
  Renderer renderer;
  Status status = Status::Ok;
  if (jpeg->openFLASH(const_cast<uint8_t *>(bench_photo), int(bench_photo_end - bench_photo), JpegRows::draw)) {
    rows.width = (jpeg->getWidth() + divide - 1) / divide, rows.height = (jpeg->getHeight() + divide - 1) / divide;
    if (!rows.strip.resize(size_t(rows.width) * 3 * JpegRows::kMaxRows))
      status = Status::OutOfMemory;
    if (panel_id && status == Status::Ok) {
      const Panel &panel = *find_panel(panel_id);
      RenderOptions options;
      options.rotation = rotation_for(panel, true);
      status = frame.create(panel);
      if (status == Status::Ok)
        status = renderer.begin(panel, {rows.width, rows.height}, options, frame);
      rows.renderer = &renderer;
    }
    jpeg->setPixelType(RGB8888);
    jpeg->setUserPointer(&rows);
    const Timer timer;
    const int ok = status == Status::Ok && jpeg->decode(0, 0, scale_flag);
    say("  1/%d %-22s %6.2f s%s", divide, panel_id ? panel_id : "decoding only", timer.ms() / 1000,
        ok && (!panel_id || renderer.complete()) ? "" : "  FAILED");
    if (!panel_id && ok) {
      // The photo ends with a wooden table: if red is not the strongest color, the decoder swapped the channels.
      uint64_t sum[3] = {};
      const size_t pixels = size_t(rows.width) * rows.last_rows;
      for (size_t i = 0; i < pixels * 3; i++)
        sum[i % 3] += rows.strip[i];
      say("      last rows: red %u, green %u, blue %u%s", unsigned(sum[0] / pixels), unsigned(sum[1] / pixels),
          unsigned(sum[2] / pixels), sum[0] > sum[2] ? "" : "  SWAPPED");
    }
    if (panel_id && ok) {
      const Timer check;
      const uint32_t crc = crc32(frame.data(), frame.bytes());
      say("      CRC of the result 0x%08X (%.0f ms)", unsigned(crc), check.ms());
    }
    jpeg->close();
  } else {
    say("  the photo does not open: error %d", jpeg->getLastError());
  }
  jpeg->~JPEGDEC();
  heap_caps_free(jpeg);
}

static void bench_screens() {
  const Panel &panel = *find_panel(PF_PANEL);
  Frame frame;
  ScreenContent content;
  content.network = "PhotoFrame-A7", content.password = "k7m2-p9xd", content.address = "photoframe-a7.local";
  content.url = "http://192.168.1.87/?c=482913", content.code = "482913", content.home_network = "Smith Home";
  if (frame.create(panel) != Status::Ok)
    return say("  not enough memory");
  const Timer timer;
  const bool ok = draw_screen(Screen::Connect, content, panel, rotation_for(panel, true), frame);
  say("drawing the Connect screen: %.0f ms%s", timer.ms(), ok ? "" : "  FAILED");
}

// Reads whole files with large blocks, without the small buffer of the Arduino File class.
static size_t read_files(const String &folder, uint8_t *block, size_t block_size, size_t limit, int depth) {
  size_t total = 0;
  DIR *entries = opendir(folder.c_str());
  if (!entries)
    return 0;
  for (const dirent *entry; total < limit && (entry = readdir(entries));) {
    const String path = folder + "/" + entry->d_name;
    if (entry->d_type == DT_DIR) {
      if (depth > 0)
        total += read_files(path, block, block_size, limit - total, depth - 1);
      continue;
    }
    const int file = open(path.c_str(), O_RDONLY);
    if (file < 0)
      continue;
    for (ssize_t n; total < limit && (n = read(file, block, block_size)) > 0;)
      total += n;
    close(file);
  }
  closedir(entries);
  return total;
}

static void measure_card(const char *name, const char *mount, uint8_t *block, size_t block_size) {
  const Timer timer;
  const size_t bytes = read_files(mount, block, block_size, 3 * 1024 * 1024, 3);
  say("  %-22s blocks of %2u KB: %.2f MB read, %.2f MB/s", name, unsigned(block_size / 1024), bytes / 1048576.0f,
      bytes / 1048.576f / timer.ms());
}

// The driver made by Espressif, on the same wires as the Arduino one.
static void bench_sdspi(uint8_t *block, size_t block_size, int khz) {
  char name[32];
  snprintf(name, sizeof(name), "SPI, IDF, %d MHz", khz / 1000);
  spi_bus_config_t bus = {};
  bus.mosi_io_num = kSdMosi, bus.miso_io_num = kSdMiso, bus.sclk_io_num = kSdSck;
  bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bus.max_transfer_sz = int(block_size);
  if (spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK)
    return say("  %s: bus not available", name);
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = SPI3_HOST;
  host.max_freq_khz = khz;
  sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
  slot.host_id = SPI3_HOST;
  slot.gpio_cs = gpio_num_t(kSdCs);
  esp_vfs_fat_mount_config_t mount = {};
  mount.format_if_mount_failed = false;
  mount.max_files = 3;
  sdmmc_card_t *card = nullptr;
  const esp_err_t error = esp_vfs_fat_sdspi_mount("/idf", &host, &slot, &mount, &card);
  if (error == ESP_OK) {
    // Consecutive sectors, without files: the speed of the card itself.
    const Timer timer;
    const size_t sectors = block_size / card->csd.sector_size, blocks = 1024 * 1024 / block_size;
    bool ok = true;
    for (size_t i = 0; ok && i < blocks; i++)
      ok = sdmmc_read_sectors(card, block, 8192 + i * sectors, sectors) == ESP_OK;
    say("  %-22s raw sectors at %d kHz: %.2f MB/s%s", name, card->real_freq_khz, blocks * block_size / 1048.576f / timer.ms(),
        ok ? "" : "  FAILED");
    for (const size_t size : {block_size / 8, block_size})
      measure_card(name, "/idf", block, size);
    esp_vfs_fat_sdcard_unmount("/idf", card);
  } else {
    say("  %s: not available (%s)", name, esp_err_to_name(error));
  }
  spi_bus_free(SPI3_HOST);
}

// The card is only read: it is never formatted, not even when it cannot be mounted.
static void bench_card() {
  constexpr size_t kBlock = 32 * 1024;
  auto *block = static_cast<uint8_t *>(heap_caps_malloc(kBlock, MALLOC_CAP_DMA));
  if (!block)
    return say("  not enough memory");
  say("SD card:");
  // SDMMC first: a card used over SPI keeps answering only over SPI until it loses power.
  pinMode(kSdCs, INPUT_PULLUP);
  SD_MMC.setPins(kSdSck, kSdMosi, kSdMiso);
  if (SD_MMC.begin("/mmc", true, false, SDMMC_FREQ_HIGHSPEED)) {
    for (const size_t size : {kBlock / 8, kBlock})
      measure_card("SDMMC, 1 line", "/mmc", block, size);
    SD_MMC.end();
  } else {
    say("  SDMMC, 1 line: not available");
  }
  for (const int khz : {20000, 40000})
    bench_sdspi(block, kBlock, khz);
  SPIClass spi(HSPI);
  spi.begin(kSdSck, kSdMiso, kSdMosi, kSdCs);
  for (const uint32_t mhz : {20, 40}) {
    char name[32];
    snprintf(name, sizeof(name), "SPI, Arduino, %u MHz", unsigned(mhz));
    if (SD.begin(kSdCs, spi, mhz * 1000000, "/spi")) {
      for (const size_t size : {kBlock / 8, kBlock})
        measure_card(name, "/spi", block, size);
      SD.end();
    } else {
      say("  %s: not available", name);
    }
  }
  heap_caps_free(block);
  spi.end();
}

void setup() {
  pinMode(kDisplayPower, OUTPUT);
  digitalWrite(kDisplayPower, LOW); // display off: only the SD card may be active
  Serial.begin(115200);
  delay(3000);
  set_allocator(bench_alloc, heap_caps_free);

  say("== photo frame benchmark ==");
  say("%s, %u MHz, PSRAM %u KB, free internal memory %u KB, Arduino %s", ESP.getChipModel(), unsigned(ESP.getCpuFreqMHz()),
      unsigned(ESP.getPsramSize() / 1024), unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), ESP_ARDUINO_VERSION_STR);
  if (!ESP.getPsramSize()) {
    say("PSRAM not found: stopping here");
    return;
  }
  bench_card();
  for (const size_t limit : {0, 32, 64, 128}) {
    internal_limit = limit * 1024;
    say("converting, blocks up to %u KB in internal memory:", unsigned(limit));
    bench_convert("GDEP073E01", true, {4000, 3000}, Dither::FloydSteinberg);
    bench_convert("GDEB0709E01", true, {4000, 3000}, Dither::FloydSteinberg);
  }
  bench_convert("GDEP073E01", false, {4000, 3000}, Dither::FloydSteinberg);
  bench_convert("GDEP073E01", false, {800, 480}, Dither::FloydSteinberg);
  bench_convert("GDEP073E01", false, {800, 480}, Dither::Jarvis);
  bench_convert("GDEP073E01", false, {800, 480}, Dither::Ordered);
  say("JPEG of 4000x3000, %.1f MB:", (bench_photo_end - bench_photo) / 1e6f);
  bench_jpeg(0, 1, nullptr);
  bench_jpeg(JPEG_SCALE_HALF, 2, nullptr);
  bench_jpeg(0, 1, "GDEP073E01");
  bench_jpeg(JPEG_SCALE_HALF, 2, "GDEP073E01");
  bench_jpeg(0, 1, "GDEB0709E01");
  bench_screens();
  bench_golden();
  say("smallest free internal memory: %u KB", unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
  say("== done ==");
}

// The report is repeated, so the serial monitor can be opened at any time.
void loop() {
  delay(15000);
  Serial.print(report);
}
