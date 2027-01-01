// Deep sleep. When it wakes up the board starts from the beginning: what it was doing is in the internal memory.
#pragma once
#include <cstdint>

namespace rest {

enum class Wake : uint8_t {
  PowerOn, // also with RST
  Restart, // asked by the firmware, or from the computer
  Fault,   // it crashed, it hung, or the voltage dropped
  Timer,
  Button,
  Released, // the button was stuck and now it is free: nobody asked for anything
};

// Why the board started. To be called before using the button, the LED or the display.
Wake wake();
// It was already down when the board went to sleep, and it still is.
bool button_stuck();

// seconds: 0 = until the button is pressed. unchanged: nothing happened since the button woke the board up, so the photo
// changes when it was already going to. stuck: the button must not wake the board up, only its release.
[[noreturn]] void start(uint32_t seconds, bool unchanged, bool stuck);

// Since the power was connected, or since RST.
struct Report {
  uint32_t by_itself = 0, by_button = 0;    // how many times it woke up
  uint32_t last_seconds = 0, last_wanted = 0; // how long it slept, and how long it was going to; 0 = until the button
};
const Report &report();
const char *name(Wake wake); // for the messages
const char *why(); // the same in more detail, for the phone: see WebDetails
uint32_t faults(); // how many times the board has ever restarted because of one

} // namespace rest
