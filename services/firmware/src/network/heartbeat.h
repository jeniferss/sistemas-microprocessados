/** @file heartbeat.h
 * Validate and track wall-station heartbeats across MQTT sessions.
 */
#pragma once
#include <Arduino.h>

struct CentralStatus {
  bool ok;
  uint32_t age; // Milliseconds since the last valid heartbeat, or NEVER.
};

/** Records MQTT session availability and resets freshness when it changes.
 * @param[in] mqttUp Whether the MQTT session is available.
 */
void heartbeatSetSession(bool mqttUp);
/** Validates a central heartbeat JSON payload and records its local arrival.
 * Invalid payloads or heartbeats received outside a session are ignored.
 * @param[in] payload Bytes containing the JSON.
 * @param[in] length Number of bytes in payload.
 * @pre payload points to at least length readable bytes.
 */
void heartbeatReceive(const uint8_t *payload, unsigned int length);
/** Checks the central's presence using the current session and local clock.
 * @return Presence and heartbeat age, or NEVER when none was received.
 */
CentralStatus heartbeatCheck();
