/** @file firmware.ino
 * Entry point for the Boia Conectada ESP32 firmware.
 *
 * Adapted from Boia Conectada v2.2 (UFABC). ESP32 WROOM-32 wiring:
 * SDA 21, SCL 22, external LED 18, board LED, and button 5 (internal pull-up).
 * Connects to a 2.4 GHz Wi-Fi network and uses MQTT/TLS on port 8883.
 * There is no physical buzzer. Copy config.example.h to config.h and supply
 * the local connection settings. This is not certified safety equipment.
 */
#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "src/hardware/led.h"
#include "src/hardware/button.h"
#include "src/tasks/sensor_task.h"
#include "src/tasks/network_task.h"

#if CONFIG_FREERTOS_UNICORE
#error "Este projeto exige ESP32 de dois nucleos (WROOM-32)."
#endif

/** Initializes the hardware, acquisition pipeline and network task. */
void setup() {
  ledBegin();
  buttonBegin();
  Serial.begin(115200);
  delay(300);
  sensorBegin();
  networkTaskStart();
  Serial.println("Mantenha o sensor parado durante 6 s de calibracao.");
}

/** Runs the paced sensor acquisition and detector processing loop. */
void loop() {
  sensorStep();
}
