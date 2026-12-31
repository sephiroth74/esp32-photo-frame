// The SD card. It is never formatted, not even when it cannot be read.
#pragma once
#include <cstdint>

namespace card {

constexpr char kFolder[] = "/sd"; // where the files appear

enum class State : uint8_t {
  Off,
  Ready,
  Missing,
  Unreadable, // there is a card, but not in a format we can read
};

// Over SDMMC, or over SPI if the card only answers that way: it happens after another firmware used it over SPI.
State start();
void stop();

struct Info {
  bool sdmmc;
  int khz;
  uint32_t megabytes;
};
Info info(); // only when ready

} // namespace card
