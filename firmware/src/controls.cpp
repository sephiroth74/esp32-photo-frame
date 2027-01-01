#include "controls.h"
#include "hardware.h"
#include "power.h"
#include <Arduino.h>
#include <atomic>

using namespace pf;

namespace controls {

constexpr uint32_t kPeriod = 10; // milliseconds. The button must give the same answer twice: contacts bounce

static QueueHandle_t gestures, signals;
static std::atomic<bool> light_wanted{true};

#if HAS_LED
static void show(Rgb color, uint32_t now) {
  constexpr uint32_t kRest = 1000; // the power stays on between two flashes
  static Rgb shown;
  static bool powered = false;
  static uint32_t lit_at = 0;
  const bool dark = color == Rgb{};
  if (!dark)
    lit_at = now;
  if (!dark && !powered) {
    power::on(power::User::Led);
    powered = true;
    delay(2); // the LED needs a moment before it listens
  }
  if (!(color == shown))
    rgbLedWrite(PIN_LED, color.r, color.g, color.b);
  shown = color;
  if (powered && now - lit_at > kRest) {
    power::off(power::User::Led);
    powered = false;
  }
}
#else
static void show(Rgb, uint32_t) {}
#endif

static void run(void *) {
  Button button;
  Light light;
  bool before = false;
  TickType_t woken = xTaskGetTickCount();
  while (true) {
    const uint32_t now = millis();
    const bool down = digitalRead(PIN_BUTTON) == LOW;
    Gesture gesture = Gesture::None;
    bool ended = false;
    if (down == before && down != button.pressed()) {
      if (down)
        button.press(now);
      else
        gesture = button.release(now), ended = true;
    }
    before = down;
    if (!ended)
      gesture = button.poll(now);
    if (ended || gesture != Gesture::None)
      xQueueSend(gestures, &gesture, 0);

    Signal signal;
    while (xQueueReceive(signals, &signal, 0))
      light.signal(signal, now);
    const Rgb color = light.color(button.led(now), now);
    show(light_wanted ? color : Rgb{}, now);
    vTaskDelayUntil(&woken, pdMS_TO_TICKS(kPeriod));
  }
}

void start(bool light) {
  light_wanted = light;
  if (gestures)
    return;
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  gestures = xQueueCreate(8, sizeof(Gesture));
  signals = xQueueCreate(4, sizeof(Signal));
  // Photos are converted on the other core.
  xTaskCreatePinnedToCore(run, "controls", 4096, nullptr, 5, nullptr, 0);
}

void use_light(bool light) { light_wanted = light; }

void signal(Signal signal) { xQueueSend(signals, &signal, portMAX_DELAY); }

bool next(Gesture &gesture) { return xQueueReceive(gestures, &gesture, 0); }

} // namespace controls
