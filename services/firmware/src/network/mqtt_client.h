/** @file mqtt_client.h
 * MQTT session, command reception and snapshot publishing interface.
 */
#pragma once
#include "../domain/telemetry.h"

// Only the network task may call the MQTT client functions below.
/** Initializes the TLS transport and MQTT client.
 * @return False if the MQTT buffer cannot be allocated; true otherwise.
 */
bool mqttBegin();
/** Checks the MQTT client connection.
 * @return True when the client considers the session connected.
 */
bool mqttConnected();
/** Processes incoming MQTT messages and connection maintenance.
 * @return False if the client is disconnected or processing fails.
 */
bool mqttLoop();
/** Connects to the configured broker, subscribes and publishes online status.
 * @return True if connection, subscriptions and status publication succeed.
 */
bool mqttConnect();
/** Aborts the transport without DISCONNECT so the broker can publish the LWT. */
void mqttAbort();
/** Publishes a payload under the configured MQTT prefix.
 * @param[in] suffix Topic suffix without a leading slash.
 * @param[in] payload Null-terminated message content.
 * @param[in] retain Whether the broker should retain the publication.
 * @return True if the client reports successful publication.
 * @pre suffix and payload point to valid null-terminated strings.
 */
bool mqttPublish(const char *suffix, const char *payload, bool retain = false);
/** Publishes a non-retained heartbeat JSON snapshot.
 * @param[in] s Sensor and detector snapshot.
 * @param[in] bootId Null-terminated identifier for this boot.
 * @return True if serialization and publication succeed.
 */
bool mqttPublishHeartbeat(const Snapshot &s, const char *bootId);
/** Publishes a non-retained full telemetry snapshot.
 * @param[in] s Sensor and detector snapshot.
 * @param[in] bootId Null-terminated identifier for this boot.
 * @return True if serialization and publication succeed.
 */
bool mqttPublishTelemetry(const Snapshot &s, const char *bootId);
/** Publishes retained alarm and state values, followed by a heartbeat.
 * @param[in] s Sensor and detector snapshot.
 * @param[in] bootId Null-terminated identifier for this boot.
 * @return True if all three publications succeed; failures can be partial.
 */
bool mqttPublishStateChange(const Snapshot &s, const char *bootId);
