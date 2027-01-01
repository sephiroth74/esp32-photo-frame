#include "board/power.h"
#include "hardware.h"
#include <Arduino.h>

namespace power {

#if !HAS_LED
#define PIN_LED_POWER PIN_EPD_POWER
#endif

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED; // display and LED are used from different tasks
static bool needed[2] = {};

static void set(User user, bool on) {
  constexpr int pins[2] = {PIN_EPD_POWER, PIN_LED_POWER};
  const int mine = int(user), other = 1 - mine;
  pinMode(pins[mine], OUTPUT);
  portENTER_CRITICAL(&lock);
  needed[mine] = on;
  gpio_set_level(gpio_num_t(pins[mine]), on || (pins[mine] == pins[other] && needed[other]));
  portEXIT_CRITICAL(&lock);
}

void on(User user) { set(user, true); }
void off(User user) { set(user, false); }

void sleep() {
  off(User::Led);
  off(User::Display);
  gpio_hold_en(gpio_num_t(PIN_EPD_POWER));
  gpio_hold_en(gpio_num_t(PIN_LED_POWER));
}

void wake() {
  gpio_hold_dis(gpio_num_t(PIN_EPD_POWER));
  gpio_hold_dis(gpio_num_t(PIN_LED_POWER));
}

} // namespace power
