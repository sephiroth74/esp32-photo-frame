// Tries the real display with the embedded photos, converted on the board. It does not use the SD card or the WiFi.
//
// By itself it shows the Connect screen, then every photo with the six inks below, one every three minutes. The NEXT
// button skips the wait. Lines sent over the serial port:
//
//   next                 like the button
//   show PHOTO/LOOK...   part of the name of a photo and how to convert it. Up to four, to compare them side by side.
//                        A look is method:brightness:contrast:saturation:strength; those left out keep the suggested value.
//                        A * before the method uses the real colors of the inks instead of the pure ones.
//                        Without PHOTO/ it is the same photo as before.
//                        Example: show 005/atkinson:1.5:1.2 *floyd-steinberg
//   convert PANEL PHOTO/LOOK   only converts a photo, for any panel of core/src/panel.cpp, and tells time and memory
//   frame                sends the image shown, as raw data
#include "display/display.h"
#include "board/photo.h"
#include "hardware.h"
#include "photoframe/canvas.h"
#include "photoframe/pfr.h"
#include "photoframe/screens.h"
#include "photos.h"
#include <Arduino.h>
#include <esp_heap_caps.h>

using namespace pf;

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

constexpr uint32_t kFirstWait = 8000; // to send a command before the first image
constexpr uint32_t kPause = 180000;   // the least time between two refreshes suggested for these panels
constexpr size_t kInternalLimit = 64 * 1024;
constexpr int kImages = 1 + sizeof(kPhotos) / sizeof(kPhotos[0]);

static const Panel &panel = *find_panel(PF_PANEL);
static const uint8_t rotation = rotation_for(panel, true);

struct Look {
  const EmbeddedPhoto *photo = nullptr;
  RenderOptions options = suggested_options(panel);
};

static Frame frame;
static int shown = 0; // images of the automatic sequence
static bool automatic = true;
static uint32_t shown_at = 0;

static void *test_alloc(size_t bytes) {
  void *block = bytes <= kInternalLimit ? heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : nullptr;
  return block ? block : heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
}

static bool draw_connect() {
  ScreenContent content;
  content.status.date = {2026, 12, 31, 4};
  content.status.hour = 18, content.status.minute = 30;
  content.status.wifi = 3, content.status.battery = 80;
  content.home_network = "Smith Home", content.address = "photoframe.local";
  content.url = "http://192.168.1.87/?c=482913", content.code = "482913";
  content.until_hour = 18, content.until_minute = 40;
  return draw_screen(Screen::Connect, content, panel, rotation, frame);
}

// An empty area means the whole screen.
static bool draw_photo(const Look &look, Rect area) {
  RenderOptions options = look.options;
  options.rotation = rotation;
  options.dest = area;
  MemoryReader file(look.photo->data, look.photo->bytes);
  const Status status = render_photo(file, panel, options, frame);
  if (status != Status::Ok)
    Serial.printf("  photo skipped: %s\n", to_string(status));
  return status == Status::Ok;
}

// From left to right: black, white, red, yellow, green, blue.
static void draw_inks() {
  Canvas canvas(frame, rotation);
  const int width = canvas.width() / panel.ideal->count;
  for (int i = 0; i < panel.ideal->count; i++)
    canvas.fill({i * width, canvas.height() - 40, width, 40}, panel.ideal->colors[i].ink);
}

static bool draw_looks(const Look *looks, int count) {
  if (count == 1)
    return draw_photo(looks[0], {});
  frame.fill(kWhite);
  Canvas canvas(frame, rotation);
  const Font &font = *fonts_for(panel.ppi).small;
  const int width = canvas.width() / 2, height = canvas.height() / 2, gap = 2;
  for (int i = 0; i < count; i++) {
    const Rect cell = {i % 2 * (width + gap), i / 2 * (height + gap), width - gap, height - gap};
    if (!draw_photo(looks[i], cell))
      return false;
    char label[48];
    snprintf(label, sizeof(label), "%d %s %.2g %.2g %.2g", i + 1, looks[i].options.palette ? "real" : "pure",
             looks[i].options.brightness, looks[i].options.contrast, looks[i].options.saturation);
    canvas.fill({cell.x, cell.y + cell.h - font.line_height, text_width(label, font) + 8, font.line_height}, kWhite);
    canvas.text(cell.x + 4, cell.y + cell.h - font.line_height + font.ascent, label, font, kBlack);
  }
  return true;
}

static void refresh(bool drawn, uint32_t from) {
  if (!drawn) {
    Serial.println("  FAILED to draw");
    return;
  }
  Serial.printf("  drawn in %u ms, CRC 0x%08X\n", unsigned(millis() - from), unsigned(crc32(frame.data(), frame.bytes())));
  display::Times times;
  const bool ok = display::show(frame, &times);
  Serial.printf("  display: start %u ms, send %u ms, refresh %u ms, stop %u ms%s\n", unsigned(times.start), unsigned(times.send),
                unsigned(times.refresh), unsigned(times.stop), ok ? "" : "  FAILED: the display does not respond");
}

static void show_next() {
  const int image = shown++ % kImages;
  Serial.printf("%s:\n", image ? kPhotos[image - 1].name : "Connect screen");
  const uint32_t from = millis();
  bool drawn = false;
  if (image == 0) {
    drawn = draw_connect();
  } else if ((drawn = draw_photo({&kPhotos[image - 1]}, {}))) {
    draw_inks();
  }
  refresh(drawn, from);
  shown_at = millis();
}

static bool parse_look(char *text, Look &look) {
  if (char *slash = strchr(text, '/')) {
    *slash = 0;
    look.photo = nullptr;
    for (const EmbeddedPhoto &photo : kPhotos)
      if (!look.photo && strstr(photo.name, text))
        look.photo = &photo;
    text = slash + 1;
  }
  char *rest = nullptr;
  if (*text == '*') {
    look.options.palette = panel.measured;
    text++;
  }
  const char *method = strtok_r(text, ":", &rest);
  if (!look.photo || !method || !parse_dither(method, look.options.dither))
    return false;
  for (float *value : {&look.options.brightness, &look.options.contrast, &look.options.saturation, &look.options.strength}) {
    const char *number = strtok_r(nullptr, ":", &rest);
    if (!number)
      break;
    *value = strtof(number, nullptr);
  }
  return true;
}

static void show_command(char *arguments) {
  Look looks[4];
  int count = 0;
  bool ok = true;
  for (char *word = strtok(arguments, " "); word && count < 4; word = strtok(nullptr, " "), count++) {
    if (count)
      looks[count].photo = looks[count - 1].photo;
    ok = parse_look(word, looks[count]) && ok;
  }
  if (!count || !ok) {
    Serial.println("not understood: unknown photo or method");
    return;
  }
  Serial.printf("%d looks:\n", count);
  const uint32_t from = millis();
  refresh(draw_looks(looks, count), from);
}

// The display does not change.
static void convert_command(char *arguments) {
  const char *id = strtok(arguments, " ");
  char *word = strtok(nullptr, " ");
  const Panel *other = id ? find_panel(id) : nullptr;
  Look look;
  if (!other || !word || !parse_look(word, look)) {
    Serial.println("not understood: unknown panel, photo or method");
    return;
  }
  look.options.rotation = rotation_for(*other, true);
  Frame result;
  const size_t before = memory_in_use();
  memory_reset_peak();
  const uint32_t from = millis();
  MemoryReader file(look.photo->data, look.photo->bytes);
  Status status = result.create(*other);
  if (status == Status::Ok)
    status = render_photo(file, *other, look.options, result);
  Serial.printf("%s for %s: %s, %u ms, %u KB, CRC 0x%08X, free PSRAM %u KB, free internal memory %u KB\n", look.photo->name,
                other->id, to_string(status), unsigned(millis() - from), unsigned((memory_peak() - before) / 1024),
                unsigned(crc32(result.data(), result.bytes())), unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
                unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

static void run(char *line) {
  automatic = false; // whoever sends commands decides what to show
  if (!strcmp(line, "next")) {
    show_next();
  } else if (!strncmp(line, "show ", 5)) {
    show_command(line + 5);
  } else if (!strncmp(line, "convert ", 8)) {
    convert_command(line + 8);
  } else if (!strcmp(line, "frame")) {
    Serial.printf("frame %dx%d, %u bytes\n", frame.width(), frame.height(), unsigned(frame.bytes()));
    Serial.write(frame.data(), frame.bytes());
    Serial.println("\nend of frame");
  } else {
    Serial.println("commands: next, show PHOTO/LOOK..., convert PANEL PHOTO/LOOK, frame");
  }
}

void setup() {
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Serial.begin(115200);
  delay(1000);
  set_allocator(test_alloc, heap_caps_free);
  if (frame.create(panel) != Status::Ok) {
    Serial.println("not enough memory");
    while (true)
      delay(1000);
  }
  Serial.printf("== display test: %s, ready ==\n", panel.name);
}

void loop() {
  static char line[200];
  static size_t length = 0;
  delay(20);
  while (Serial.available()) {
    const char c = char(Serial.read());
    if (c == '\n' || c == '\r') {
      line[length] = 0;
      if (length)
        run(line);
      length = 0;
    } else if (length + 1 < sizeof(line)) {
      line[length++] = c;
    }
  }
  const uint32_t wait = shown ? kPause : kFirstWait;
  if (digitalRead(PIN_BUTTON) == LOW || (automatic && shown < kImages && millis() - shown_at > wait))
    show_next();
}
