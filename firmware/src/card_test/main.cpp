// Tries the SD card and the settings: finds the photos, converts them, and keeps the copies in the folder .photoframe of
// the card.
// The photos themselves are only read.
//
// The NEXT button: short = next photo on the display, long = blue flash, 20 seconds = three red flashes. The LED follows
// docs/DEVICE_UX.md. Lines sent over the serial port:
//
//   card            what card it is, and how fast it reads
//   next [COUNT]    loads the next photos, without showing them
//   again           loads the last photo again
//   show            sends the last photo loaded to the display
//   settings        what is written in settings.json
//   set JSON        changes some settings and saves them. Example: set {"photos":{"order":"name","folder":"holidays"}}
//   defaults        goes back to the default settings
//   go PATH         the next photo is the one after this path
//   light none|working|ok|failure     it also tells if the LED is powered
//   press MS        as if the button were held for so many milliseconds; other commands can follow meanwhile
//   clear           deletes the copies, to measure the conversion again
#include "../controls.h"
#include "../display/display.h"
#include "../features.h"
#include "../jpeg.h"
#include "../storage/card.h"
#include "../storage/internal.h"
#include "photoframe/settings.h"
#include <Arduino.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <unistd.h>

using namespace pf;

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

constexpr size_t kInternalLimit = 64 * 1024;

static const Panel &panel = *find_panel(PF_PANEL);
static Frame frame;
static PhotoPosition position;
static Settings settings;

static void *test_alloc(size_t bytes) {
  void *block = bytes <= kInternalLimit ? heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : nullptr;
  return block ? block : heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
}

// The card is on only while it is needed: never together with the display.
static bool start_card() {
  static const char *const states[] = {"off", "ready", "SD-01: not found", "SD-02: cannot be read"};
  const uint32_t from = millis();
  const card::State state = card::start();
  Serial.printf("card %s, %u ms\n", states[int(state)], unsigned(millis() - from));
  return state == card::State::Ready;
}

static void describe_card() {
  if (!start_card())
    return;
  const card::Info info = card::info();
  Serial.printf("  %u MB, %s at %d kHz\n", unsigned(info.megabytes), info.sdmmc ? "SDMMC" : "SPI", info.khz);
  if (DIR *folder = opendir(card::kFolder)) {
    int count = 0;
    while (const dirent *entry = readdir(folder)) {
      if (count++ < 20)
        Serial.printf("  %s%s\n", entry->d_name, entry->d_type == DT_DIR ? "/" : "");
    }
    closedir(folder);
    Serial.printf("  %d in the main folder\n", count);
  }
  FileReader file;
  static uint8_t block[4096];
  if (*position.path) {
    char last[600];
    snprintf(last, sizeof(last), "%s/%s", card::kFolder, position.path);
    size_t total = 0;
    const uint32_t from = millis();
    if (file.open(last) == Status::Ok)
      while (const size_t count = file.read(block, sizeof(block)))
        total += count;
    Serial.printf("  last photo: %u KB in %u ms\n", unsigned(total / 1024), unsigned(millis() - from));
  }
  file.close();
  card::stop();
}

static bool load(bool next) {
  controls::signal(Signal::Working);
  static const char *const results[] = {"shown", "no photos", "no photo can be opened", "the card does not respond"};
  if (!start_card()) {
    controls::signal(Signal::Failure);
    return false;
  }
  Library::Config config;
  config.folder = card::kFolder;
  config.inside = settings.folder;
  config.panel = &panel;
  config.options = render_options(settings, panel);
  config.order = settings.order;
  config.convert = kJpegEnabled ? render_jpeg : nullptr;
  Library library(config);
  memory_reset_peak();
  const uint32_t from = millis();
  Library::Result result = Library::Result::Shown;
  if (next)
    result = library.next(position, frame);
  else if (library.load(position, frame) != Status::Ok)
    result = Library::Result::NoneReadable;
  const uint32_t took = millis() - from;
  const Library::Outcome &outcome = library.outcome();
  Serial.printf("%s: %s, %s%s%s, %u ms, %u KB, CRC 0x%08X, %u photos, round %u\n", position.path, results[int(result)],
                to_string(outcome.status), outcome.known ? ", known" : "", outcome.saved ? ", copy saved" : "", unsigned(took),
                unsigned(memory_peak() / 1024), unsigned(crc32(frame.data(), frame.bytes())), unsigned(library.photos()),
                unsigned(position.round));
  card::stop();
  const bool ok = result == Library::Result::Shown;
  controls::signal(ok ? Signal::None : Signal::Failure);
  return ok;
}

static void show() {
  display::Times times;
  const bool ok = frame.bytes() && display::show(frame, &times);
  Serial.printf("display: refresh %u ms%s\n", unsigned(times.refresh), ok ? "" : ", FAILED");
}

// Only what Library wrote: files with the name of a copy, and the folders left empty.
static void clear_copies() {
  if (!start_card())
    return;
  int deleted = 0;
  for (int group = 0; group < 16; group++) {
    char folder[40], path[300];
    snprintf(folder, sizeof(folder), "%s/.photoframe/%x", card::kFolder, group);
    while (DIR *entries = opendir(folder)) { // from the start every time: the folder changes while it is read
      const dirent *entry = readdir(entries);
      if (entry)
        snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);
      closedir(entries);
      if (!entry || strspn(strrchr(path, '/') + 1, "0123456789abcdef") != 16 || unlink(path) != 0)
        break;
      deleted++;
    }
    rmdir(folder);
  }
  Serial.printf("%d copies deleted\n", deleted);
  card::stop();
}

static void load_all_settings() {
  static const char *const files[] = {"read", "missing: using the defaults", "damaged: using the defaults"};
  const uint32_t from = millis();
  const bool started = internal::start();
  const uint32_t mounted = millis();
  const SettingsFile file = load_settings(internal::kSettings, panel, kFeatures, settings);
  Serial.printf("internal memory %s, %u ms; settings %s, %u ms\n", started ? "ready" : "FAULTY", unsigned(mounted - from),
                files[int(file)], unsigned(millis() - mounted));
}

static void print_settings() {
  Buffer<char> json;
  if (write_settings(settings, json))
    Serial.println(json.data());
  const uint32_t wait = seconds_to_next_photo(settings.timing, -1);
  Serial.printf("the photo changes %s", wait == kNever ? "only with NEXT\n" : "");
  if (wait != kNever)
    Serial.printf("every %u minutes\n", unsigned(wait / 60));
}

static void change_settings(const char *json) {
  const SettingsResult result = read_settings(json, strlen(json), panel, kFeatures, settings);
  if (!result.readable)
    return Serial.println("this is not JSON: nothing changed"), void();
  if (result.refused)
    Serial.printf("%d refused, the first is %s\n", result.refused, result.first);
  const uint32_t from = millis();
  const bool saved = save_settings(internal::kSettings, settings);
  controls::use_light(settings.led);
  Serial.printf("%s, %u ms\n", saved ? "saved" : "NOT saved", unsigned(millis() - from));
}

// The pin is pulled to ground as the button does, without risks if someone presses it at the same time.
static void press(void *ms) {
  const gpio_num_t pin = gpio_num_t(PIN_BUTTON);
  gpio_set_level(pin, 0);
  gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);
  vTaskDelay(pdMS_TO_TICKS(uint32_t(ms)));
  gpio_set_direction(pin, GPIO_MODE_INPUT);
  vTaskDelete(nullptr);
}

static void run(char *line) {
  if (!strcmp(line, "card")) {
    describe_card();
  } else if (!strncmp(line, "next", 4)) {
    for (int i = max(1, atoi(line + 4)); i > 0; i--)
      load(true);
  } else if (!strcmp(line, "again")) {
    load(false);
  } else if (!strcmp(line, "show")) {
    show();
  } else if (!strcmp(line, "settings")) {
    print_settings();
  } else if (!strncmp(line, "set ", 4)) {
    change_settings(line + 4);
  } else if (!strcmp(line, "defaults")) {
    settings = default_settings(panel, kFeatures);
    controls::use_light(settings.led);
    Serial.println(save_settings(internal::kSettings, settings) ? "saved" : "NOT saved");
  } else if (!strncmp(line, "go ", 3)) {
    strlcpy(position.path, line + 3, sizeof(position.path));
  } else if (!strncmp(line, "light ", 6)) {
    static const char *const names[] = {"none", "working", "ok", "failure"};
    for (int i = 0; i < 4; i++)
      if (!strcmp(line + 6, names[i]))
        controls::signal(Signal(i));
    delay(100);
    Serial.printf("LED %s\n", REG_READ(GPIO_OUT_REG) >> PIN_LED_POWER & 1 ? "powered" : "without power");
  } else if (!strncmp(line, "press ", 6)) {
    xTaskCreate(press, "press", 2048, reinterpret_cast<void *>(uint32_t(atoi(line + 6))), 4, nullptr);
  } else if (!strcmp(line, "clear")) {
    clear_copies();
  } else {
    Serial.println("commands: card, next [COUNT], again, show, settings, set JSON, defaults, go PATH, light NAME, press MS, clear");
  }
  Serial.println("done");
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  set_allocator(test_alloc, heap_caps_free);
  display::hold();
  load_all_settings();
  position.round = esp_random();
  controls::start(settings.led);
  Serial.printf("== card test: %s, ready ==\n", panel.name);
}

void loop() {
  static char line[600];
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
  Gesture gesture;
  while (controls::next(gesture)) {
    static const char *const names[] = {"released without a gesture", "short", "long", "full reset"};
    Serial.printf("button: %s\n", names[int(gesture)]);
    if (gesture == Gesture::Short && load(true))
      show();
    else if (gesture == Gesture::Long)
      controls::signal(Signal::Ok);
    else if (gesture == Gesture::Reset)
      controls::signal(Signal::Failure);
  }
}
