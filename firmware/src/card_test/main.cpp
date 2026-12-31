// Tries the SD card: finds the photos, converts them, and keeps the copies in the folder .photoframe of the card.
// The photos themselves are only read. The NEXT button loads the next photo and shows it. Lines sent over the serial port:
//
//   card            what card it is, and how fast it reads
//   next [COUNT]    loads the next photos, without showing them
//   again           loads the last photo again
//   show            sends the last photo loaded to the display
//   order random|name
//   go PATH         the next photos are those after this path, by name. Example: go holidays/
//   clear           deletes the copies, to measure the conversion again
#include "../display/display.h"
#include "../jpeg.h"
#include "../storage/card.h"
#include "photoframe/library.h"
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
static Library::Config config;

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
  static const char *const results[] = {"shown", "no photos", "no photo can be opened", "the card does not respond"};
  if (!start_card())
    return false;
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
  return result == Library::Result::Shown;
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
  } else if (!strncmp(line, "order ", 6)) {
    config.order = strcmp(line + 6, "name") ? PhotoOrder::Random : PhotoOrder::Name;
  } else if (!strncmp(line, "go ", 3)) {
    strlcpy(position.path, line + 3, sizeof(position.path));
    config.order = PhotoOrder::Name;
  } else if (!strcmp(line, "clear")) {
    clear_copies();
  } else {
    Serial.println("commands: card, next [COUNT], again, show, order random|name, go PATH, clear");
  }
  Serial.println("done");
}

void setup() {
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Serial.begin(115200);
  delay(1000);
  set_allocator(test_alloc, heap_caps_free);
  config.folder = card::kFolder;
  config.panel = &panel;
  config.options = suggested_options(panel);
  config.options.rotation = rotation_for(panel, true);
  config.convert = kJpegEnabled ? render_jpeg : nullptr;
  position.round = esp_random();
  Serial.printf("== card test: %s, ready ==\n", panel.name);
}

void loop() {
  static char line[300];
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
  if (digitalRead(PIN_BUTTON) == LOW && load(true))
    show();
}
