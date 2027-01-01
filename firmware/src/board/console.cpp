#include "board/console.h"
#include "hardware.h"
#include <Arduino.h>

namespace console {

char *line() {
  static char text[600];
  static size_t length = 0;
  while (Serial.available()) {
    const char c = char(Serial.read());
    if (c != '\n' && c != '\r') {
      if (length + 1 < sizeof(text))
        text[length++] = c;
    } else if (length) {
      text[length] = 0;
      length = 0;
      return text;
    }
  }
  return nullptr;
}

// The pin is pulled to ground as the button does, without risks if someone presses it at the same time.
static void hold(void *ms) {
  const gpio_num_t pin = gpio_num_t(PIN_BUTTON);
  gpio_set_level(pin, 0);
  gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);
  vTaskDelay(pdMS_TO_TICKS(uint32_t(ms)));
  gpio_set_direction(pin, GPIO_MODE_INPUT);
  vTaskDelete(nullptr);
}

void press(uint32_t ms) { xTaskCreate(hold, "press", 2048, reinterpret_cast<void *>(ms), 4, nullptr); }

} // namespace console
