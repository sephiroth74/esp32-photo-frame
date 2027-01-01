// The regulator that feeds the display can feed the LED too: it goes off only when nobody needs it.
#pragma once

namespace power {

enum class User { Display, Led };
void on(User user);
void off(User user);

// Everything off, and it stays so while the board sleeps. wake() gives the pins back.
void sleep();
void wake();

} // namespace power
