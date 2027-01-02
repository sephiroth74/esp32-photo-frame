// The SD card. It is never formatted, not even when it cannot be read. One task at a time: from start() to stop() the others
// wait.
#pragma once
#include <cstdint>

namespace card {

constexpr char kFolder[] = "/sd"; // where the files appear

enum class State : uint8_t {
  Off,
  Ready,
  Missing,
  Unreadable, // there is a card, but not in a format we can read
  Busy,       // another task is using it
};

// Over SDMMC, or over SPI if the card only answers that way: it happens after another firmware used it over SPI.
// longest_ms: how long to wait for the other task before answering Busy.
State start(uint32_t longest_ms = UINT32_MAX);
void stop(); // nothing happens if this task is not using it
void hide(bool on); // to try the frame without a card: from now on it is Missing
bool wanted(); // another task is waiting for it: who can continue later should give it up

struct Info {
  bool sdmmc;
  int khz;
  uint32_t megabytes;
  const char *type, *format; // "SDHC", "FAT32"
};
Info info();       // only when ready
uint64_t room();   // bytes still free, the same. On some cards it takes a few seconds

} // namespace card
