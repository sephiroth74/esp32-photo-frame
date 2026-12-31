// Benchmark for the ProS3-D: how long a photo takes to convert on the board, how much memory it needs, and whether the
// result is the same as on a computer. It does not touch the display, and it only reads from the SD card.
#include "../../../core/tests/golden.h"
#include "photoframe/screens.h"
#include <Arduino.h>
#include <JPEGDEC.h>
#include <SD.h>
#include <SPI.h>
#include <esp_heap_caps.h>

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
  const size_t before = memory_in_use();
  if (!rows.data.data() || frame.create(panel) != Status::Ok || renderer.begin(panel, photo, options, frame) != Status::Ok)
    return say("  %s %dx%d: not enough memory", panel_id, photo.w, photo.h);
  const Timer timer;
  for (int y = 0; y < photo.h; y++)
    renderer.push(rows.row(y));
  say("  %-11s %-9s %4dx%-4d %-15s %6.2f s, %4u KB", panel_id, portrait ? "portrait" : "landscape", photo.w, photo.h,
      to_string(dither), timer.ms() / 1000, unsigned((memory_peak() - before) / 1024));
}

// Collects the blocks given by the JPEG decoder into rows, and passes them on.
struct JpegRows {
  Renderer *renderer = nullptr;
  Buffer<uint8_t> strip;
  int width = 0, height = 0;
  static constexpr int kMaxRows = 16;

  static int draw(JPEGDRAW *block) {
    JpegRows &self = *static_cast<JpegRows *>(block->pUser);
    const auto *source = reinterpret_cast<const uint8_t *>(block->pPixels);
    const int columns = min(block->iWidthUsed, self.width - block->x), rows = min(block->iHeight, self.height - block->y);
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
      for (size_t i = 0; i < rows.strip.size(); i++)
        sum[i % 3] += rows.strip[i];
      say("      last rows: red %u, green %u, blue %u%s", unsigned(sum[0] * 3 / rows.strip.size()),
          unsigned(sum[1] * 3 / rows.strip.size()), unsigned(sum[2] * 3 / rows.strip.size()), sum[0] > sum[2] ? "" : "  SWAPPED");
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

static size_t read_files(File folder, uint8_t *block, size_t block_size, size_t limit, int depth) {
  size_t total = 0;
  while (total < limit) {
    File file = folder.openNextFile();
    if (!file)
      break;
    if (file.isDirectory()) {
      if (depth > 0)
        total += read_files(file, block, block_size, limit - total, depth - 1);
      continue;
    }
    for (size_t n; total < limit && (n = file.read(block, block_size)) > 0;)
      total += n;
  }
  return total;
}

static void bench_card() {
  SPIClass spi(HSPI);
  spi.begin(kSdSck, kSdMiso, kSdMosi, kSdCs);
  constexpr size_t kBlock = 16 * 1024;
  auto *block = static_cast<uint8_t *>(heap_caps_malloc(kBlock, MALLOC_CAP_DMA));
  for (const uint32_t mhz : {20, 40}) {
    if (!block || !SD.begin(kSdCs, spi, mhz * 1000000)) {
      say("  SD card at %u MHz: not available", unsigned(mhz));
      continue;
    }
    const Timer timer;
    const size_t bytes = read_files(SD.open("/"), block, kBlock, 3 * 1024 * 1024, 3);
    say("  SD card at %u MHz: %.2f MB read, %.2f MB/s", unsigned(mhz), bytes / 1048576.0f, bytes / 1048.576f / timer.ms());
    SD.end();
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
  for (const size_t limit : {size_t(0), size_t(32 * 1024)}) {
    internal_limit = limit;
    say("%s", limit ? "converting, small buffers in internal memory:" : "converting, everything in PSRAM:");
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
  bench_card();
  bench_golden();
  say("smallest free internal memory: %u KB", unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
  say("== done ==");
}

// The report is repeated, so the serial monitor can be opened at any time.
void loop() {
  delay(15000);
  Serial.print(report);
}
