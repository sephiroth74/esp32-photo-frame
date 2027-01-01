#include "board/battery.h"
#include "hardware.h"

#if HAS_BATTERY
#include <Arduino.h>
#include <Wire.h>

// MAX17048. It is fed by the battery, so it keeps counting while the board sleeps.
namespace battery {

constexpr uint8_t kAddress = 0x36, kVoltage = 0x02, kPercent = 0x04; // registers of 16 bits, the high byte comes first
constexpr int kLeastMillivolts = 2500; // below this there is no battery, or the value makes no sense

static bool read_register(uint8_t code, uint32_t &value) {
  Wire.beginTransmission(kAddress);
  Wire.write(code);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(kAddress, uint8_t(2)) != 2)
    return false;
  value = Wire.read() << 8;
  value |= Wire.read();
  return true;
}

pf::Charge read() {
  Wire.begin(PIN_BATTERY_SDA, PIN_BATTERY_SCL, 400000);
  Wire.setTimeOut(20);
  uint32_t voltage = 0, percent = 0;
  const bool ok = read_register(kVoltage, voltage) && read_register(kPercent, percent);
  Wire.end();
  pf::Charge charge;
  charge.millivolts = int(voltage * 5 / 64); // steps of 78.125 uV
  if (ok && charge.millivolts >= kLeastMillivolts)
    charge.percent = min(int((percent + 128) / 256), 100); // steps of 1/256 %
  return charge;
}

} // namespace battery

#else

namespace battery {
pf::Charge read() { return {}; }
} // namespace battery

#endif
