/** @file telemetry.h
 * Sensor snapshots and acknowledgements exchanged between tasks.
 */
#pragma once
#include <Arduino.h>
#include "state_machine.h"

constexpr uint32_t NEVER = 0xFFFFFFFFu; // No heartbeat received.

struct Snapshot {
  State state;
  uint32_t uptime, eventCount, gapCount, centralAge;
  float aRms, wRms, thresholdA, thresholdW;
  bool alarm, sensorOk, windowReady, centralOk;
  char fault[40];
};

struct Ack {
  char text[64];
};
