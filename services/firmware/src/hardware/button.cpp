/** @file button.cpp
 * Debounces the physical button and recognizes short and long presses.
 */
#include "button.h"

/** @copydoc buttonBegin */
void buttonBegin() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
}

/** @copydoc buttonPoll */
ButtonEvent buttonPoll(uint32_t now) {
  static bool rawPrevious = HIGH, stable = HIGH, longHandled = false;
  static uint32_t rawSince = 0, pressedSince = 0;
  ButtonEvent event = ButtonEvent::NONE;
  const bool raw = digitalRead(BUTTON_PIN);
  if (raw != rawPrevious) {
    rawPrevious = raw;
    rawSince = now;
  }
  if (raw != stable && now - rawSince >= 30) { // Require 30 ms stability.
    stable = raw;
    if (stable == LOW) {
      pressedSince = now;
      longHandled = false;
    } else if (!longHandled && now - pressedSince < 1000)
      event = ButtonEvent::SHORT_PRESS;
  }
  if (stable == LOW && !longHandled && now - pressedSince >= 1000) {
    longHandled = true;
    event = ButtonEvent::LONG_PRESS;
  }
  return event;
}
