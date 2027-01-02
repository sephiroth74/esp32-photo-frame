// Commands over the serial port to try the frame without waiting for hours or touching it. With PF_CONSOLE=0 they are not in
// the firmware. They last until RST, except the settings. Lines:
//
//   status              what is on the display, and how the last sleep went
//   settings            what people chose
//   set JSON            changes some settings and saves them. Example: set {"change":{"every_minutes":5}}
//   press MS            as if the button were held for so many milliseconds
//   every SECONDS       time between two photos, even shorter than the settings allow. No sleep is longer than this
//   usb on|off|auto     off = as if it were on battery: it sleeps, and the serial port disappears with it
//   battery PERCENT [N] as if that were the charge, for the next N wake-ups; 0 wake-ups, or no number = until RST
//   home on|off         off = as if the home WiFi were no longer there
//   card on|off         off = as if the SD card were not there
//   clock               the time needs to be corrected, as happens once a day
//   crash               the next photo that has to be converted crashes the board
//   hang                the board stops answering: after ten minutes it must restart
#pragma once
#include "photoframe/library.h"
#include "photoframe/settings.h"
#include "photoframe/web_api.h"

namespace test {

#if PF_CONSOLE
void start(pf::Settings &settings);
void run(pf::Flow &flow, pf::Settings &settings, uint32_t now_s);
bool usb(bool real);
pf::Charge battery(const pf::Charge &real);
uint32_t sleep(uint32_t seconds);
void home(pf::JoinRequest &real);
pf::Library::Convert convert(pf::Library::Convert real);
#else
inline void start(pf::Settings &) {}
inline void run(pf::Flow &, pf::Settings &, uint32_t) {}
inline bool usb(bool real) { return real; }
inline pf::Charge battery(const pf::Charge &real) { return real; }
inline uint32_t sleep(uint32_t seconds) { return seconds; }
inline void home(pf::JoinRequest &) {}
inline pf::Library::Convert convert(pf::Library::Convert real) { return real; }
#endif

} // namespace test
