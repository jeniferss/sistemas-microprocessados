/** @file led.cpp
 * Drives the LED patterns for detector state, test and alarm.
 */
#include "led.h"

/** @copydoc ledBegin */
void ledBegin() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(BOARD_LED_PIN, OUTPUT);
  digitalWrite(BOARD_LED_PIN, LOW);
}

/** @copydoc ledUpdate */
void ledUpdate(State state, bool testing, bool alarmLatched, uint32_t now) {
  bool led = state == State::VIGIANDO;
  if (state == State::CALIBRANDO || state == State::ESTABILIZANDO)
    led = (now / 250) % 2;
  if (state == State::SUSPEITA)
    led = (now / 100) % 2;
  if (state == State::FALHA) {
    const uint32_t t = now % 2000;
    led = t < 200 || (t >= 400 && t < 600);
  }
  // Testing and a latched alarm override the state-specific pattern.
  if (testing || alarmLatched)
    led = true;
  digitalWrite(LED_PIN, led);
  digitalWrite(BOARD_LED_PIN, alarmLatched ? HIGH : LOW);
}
