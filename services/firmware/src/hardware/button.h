/** @file button.h
 * Debounced physical button events.
 */
#pragma once
#include <Arduino.h>

constexpr uint8_t BUTTON_PIN = 5;

enum class ButtonEvent : uint8_t { NONE, SHORT_PRESS, LONG_PRESS };

/** Configures the active-low button pin with its internal pull-up. */
void buttonBegin();
/** Debounces the button and detects short and long presses.
 * @param[in] now Current uptime in milliseconds.
 * @return SHORT_PRESS on release, LONG_PRESS once after one second held, or
 *         NONE when no event is available.
 */
ButtonEvent buttonPoll(uint32_t now);
