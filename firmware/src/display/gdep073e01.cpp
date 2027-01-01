// 7.3" 800x480, six colors. Commands and values are those of the Good Display library used by the previous firmware.
#if PANEL_GDEP073E01
#include "display/display.h"
#include "board/power.h"
#include "hardware.h"
#include <Arduino.h>
#include <SPI.h>
#include <atomic>

namespace display {

static const SPISettings kSpi(10000000, MSBFIRST, SPI_MODE0);
constexpr uint32_t kPowerTimeout = 5000, kRefreshTimeout = 60000; // milliseconds
constexpr uint32_t kShortestRefresh = 1000;                       // anything faster means that nothing was drawn

constexpr uint8_t kPowerOff = 0x02, kPowerOn = 0x04, kData = 0x10, kRefresh = 0x12;

struct Command {
  uint8_t code, count, values[6];
};

// The start sequence of EPD_init_fast() in the library: its refresh took 20 or 31 seconds. The other one, EPD_init(),
// which GxEPD2 uses too, took from 17 to 27 seconds but left faded stripes on dark areas: do not go back to it.
constexpr Command kStart[] = {
    {0xAA, 6, {0x49, 0x55, 0x20, 0x08, 0x09, 0x18}}, // CMDH
    {0x01, 6, {0x3F, 0x00, 0x32, 0x2A, 0x0E, 0x2A}}, // power
    {0x00, 2, {0x5F, 0x69}},                         // panel settings
    {0x03, 4, {0x00, 0x54, 0x00, 0x44}},             // power off sequence
    {0x05, 4, {0x40, 0x1F, 0x1F, 0x2C}},             // booster 1
    {0x06, 4, {0x6F, 0x1F, 0x16, 0x25}},             // booster 2
    {0x08, 4, {0x6F, 0x1F, 0x1F, 0x22}},             // booster 3
    {0x13, 2, {0x00, 0x04}},                         // IPC
    {0x30, 1, {0x02}},                               // refresh clock
    {0x41, 1, {0x00}},                               // temperature sensor: the internal one
    {0x50, 1, {0x3F}},                               // border and data interval
    {0x60, 2, {0x02, 0x00}},                         // gate and source timing
    {0x61, 4, {0x03, 0x20, 0x01, 0xE0}},             // resolution, 800x480
    {0x82, 1, {0x1E}},                               // VCOM
    {0x84, 1, {0x01}},                               // T_VDCS
    {0x86, 1, {0x00}},                               // AGID
    {0xE3, 1, {0x2F}},                               // power saving
    {0xE0, 1, {0x00}},                               // CCSET
    {0xE6, 1, {0x00}},                               // TSSET
};

static void send(uint8_t code, const uint8_t *data = nullptr, size_t bytes = 0) {
  digitalWrite(PIN_EPD_CS, LOW);
  digitalWrite(PIN_EPD_DC, LOW);
  SPI.write(code);
  digitalWrite(PIN_EPD_DC, HIGH);
  if (bytes)
    SPI.writeBytes(data, bytes);
  digitalWrite(PIN_EPD_CS, HIGH);
}

// BUSY is low while the panel works.
static bool wait(uint32_t timeout) {
  const uint32_t start = millis();
  while (digitalRead(PIN_EPD_BUSY) == LOW) {
    if (millis() - start > timeout)
      return false;
    delay(10);
  }
  return true;
}

void hold() {
  // Low is also the reset of the panel. Pins left high would keep feeding it through its inputs.
  for (const int pin : {PIN_EPD_RST, PIN_EPD_DC, PIN_EPD_CS, PIN_EPD_SCK, PIN_EPD_MOSI}) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

static bool start() {
  power::on(power::User::Display);
  pinMode(PIN_EPD_BUSY, INPUT_PULLDOWN); // an unplugged display looks busy, so it is noticed
  pinMode(PIN_EPD_RST, OUTPUT);
  pinMode(PIN_EPD_DC, OUTPUT);
  pinMode(PIN_EPD_CS, OUTPUT);
  digitalWrite(PIN_EPD_CS, HIGH);
  digitalWrite(PIN_EPD_RST, HIGH);
  SPI.begin(PIN_EPD_SCK, -1, PIN_EPD_MOSI, -1);
  SPI.beginTransaction(kSpi);
  delay(500); // the voltage settles
  digitalWrite(PIN_EPD_RST, LOW);
  delay(10);
  digitalWrite(PIN_EPD_RST, HIGH);
  delay(10);
  for (const Command &command : kStart)
    send(command.code, command.values, command.count);
  send(kPowerOn);
  delay(1);
  return wait(kPowerTimeout);
}

static void stop() {
  const uint8_t none = 0;
  send(kPowerOff, &none, 1);
  delay(1);
  wait(kPowerTimeout);
  SPI.endTransaction();
  SPI.end();
  hold();
  power::off(power::User::Display);
}

static Times measured;
static uint32_t lap_from = 0;
static std::atomic<bool> working{false}; // refresh in progress
static bool drawn = false;

static uint32_t lap() {
  const uint32_t now = millis(), elapsed = now - lap_from;
  lap_from = now;
  return elapsed;
}

static void end() {
  const bool ok = wait(kRefreshTimeout);
  measured.refresh = lap();
  SPI.beginTransaction(kSpi);
  stop();
  measured.stop = lap();
  drawn = ok && measured.refresh >= kShortestRefresh;
  working = false;
}

static void watch(void *) {
  end();
  vTaskDelete(nullptr);
}

bool begin(const pf::Frame &frame) {
  constexpr size_t kBytes = 800 * 480 / 2;
  if (frame.bytes() != kBytes || frame.format() != pf::PixelFormat::Color4)
    return false;
  measured = {};
  drawn = false;
  lap_from = millis();
  const bool ok = start();
  measured.start = lap();
  if (!ok) {
    stop();
    return false;
  }
  send(kData, frame.data(), frame.bytes());
  measured.send = lap();
  const uint8_t none = 0;
  send(kRefresh, &none, 1);
  delay(1); // the panel needs at least 200 us before BUSY means something
  SPI.endTransaction(); // the other task starts its own
  working = true;
  if (xTaskCreatePinnedToCore(watch, "display", 4096, nullptr, 4, nullptr, 0) == pdPASS)
    return true;
  end();
  return drawn;
}

bool refreshing() { return working; }

bool finish() {
  while (working)
    delay(10);
  return drawn;
}

bool show(const pf::Frame &frame, Times *times) {
  const bool ok = begin(frame) && finish();
  if (times)
    *times = measured;
  return ok;
}

} // namespace display
#endif
