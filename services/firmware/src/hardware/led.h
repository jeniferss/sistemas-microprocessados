/** @file led.h
 * Detector status and test indication on the physical LED.
 */
#pragma once
#include <Arduino.h>
#include "../domain/state_machine.h"

// The external indicator remains on GPIO 18.
constexpr uint8_t LED_PIN = 18;

// Use the board definition when available; GPIO 2 is common on ESP32 DevKit.
#ifdef LED_BUILTIN
constexpr uint8_t BOARD_LED_PIN = LED_BUILTIN;
#else
constexpr uint8_t BOARD_LED_PIN = 2;
#endif
static_assert(LED_PIN != BOARD_LED_PIN, "External and board LEDs must use different pins.");

/** Configures the external and board LED outputs and initially turns them off. */
void ledBegin();
/** Updates the external LED pattern and the board's latched-alarm indicator.
 * The board LED remains on for a latched alarm regardless of Wi-Fi status.
 * @param[in] state Current detector state.
 * @param[in] testing Whether the LED test is active.
 * @param[in] alarmLatched Whether an alarm is latched.
 * @param[in] now Current uptime in milliseconds.
 */
void ledUpdate(State state, bool testing, bool alarmLatched, uint32_t now);
