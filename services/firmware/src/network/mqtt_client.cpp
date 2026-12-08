/** @file mqtt_client.cpp
 * Implements MQTT command handling and publication over TLS.
 */
#include "mqtt_client.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "heartbeat.h"
#include "mqtt_topics.h"
#include "../tasks/sensor_task.h"
#include "../../config.h"

static_assert(MQTT_PORT > 0 && MQTT_PORT <= 65535 && MQTT_PORT == static_cast<uint16_t>(MQTT_PORT),
              "MQTT_PORT deve estar entre 1 e 65535.");

static WiFiClientSecure transport;
static PubSubClient mqtt(transport);

/** Parses a bounded numeric MQTT payload without accepting embedded NUL bytes.
 * @param[in] payload Readable payload bytes.
 * @param[in] length Number of bytes in payload.
 * @param[out] v Parsed finite value when parsing succeeds.
 * @return True if the entire payload is a valid finite number.
 */
static bool parseNumber(const uint8_t *payload, unsigned int length, float &v) {
  if (length == 0 || length > 24)
    return false;
  char text[25];
  memcpy(text, payload, length);
  text[length] = '\0';
  // Reject embedded NUL so a truncated numeric prefix cannot be accepted.
  for (unsigned int i = 0; i < length; ++i)
    if (text[i] == '\0')
      return false;
  char *end = nullptr;
  v = strtof(text, &end);
  if (end == text || !isfinite(v))
    return false;
  while (*end && isspace(static_cast<unsigned char>(*end)))
    ++end;
  return *end == '\0';
}

/** Routes incoming heartbeats and commands to the appropriate task.
 * @param[in] topic Null-terminated MQTT topic.
 * @param[in] payload Readable message bytes.
 * @param[in] length Number of bytes in payload.
 */
static void mqttCallback(char *topic, uint8_t *payload, unsigned int length) {
  if (topicIs(topic, "central/hb")) {
    heartbeatReceive(payload, length);
    return;
  }
  Command command = {};
  bool valid = false;
  if (topicIs(topic, "cmd")) {
    const char *names[] = {"ARM", "DISARM", "ACK", "TEST"};
    for (uint8_t i = 0; i < 4; ++i) {
      if (length == strlen(names[i]) && memcmp(payload, names[i], length) == 0) {
        command.op = static_cast<Op>(i);
        valid = true;
        break;
      }
    }
  } else if (topicIs(topic, "set/threshold_a")) {
    command.op = Op::SET_A;
    valid = parseNumber(payload, length, command.value);
  } else if (topicIs(topic, "set/threshold_w")) {
    command.op = Op::SET_W;
    valid = parseNumber(payload, length, command.value);
  }
  if (!valid) {
    if (!mqttPublish("ack", "rejected:format"))
      mqttAbort();
    return;
  }
  if (!sensorEnqueueCommand(command) && !mqttPublish("ack", "rejected:queue_full"))
    mqttAbort();
}

/** @copydoc mqttBegin */
bool mqttBegin() {
  transport.setCACert(CA_CERT);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  mqtt.setKeepAlive(15);
  mqtt.setSocketTimeout(3);
  if (!mqtt.setBufferSize(896)) {
    Serial.println("[MQTT] Falha alocando buffer.");
    return false;
  }
  return true;
}

/** @copydoc mqttConnected */
bool mqttConnected() {
  return mqtt.connected();
}

/** @copydoc mqttLoop */
bool mqttLoop() {
  return mqtt.loop();
}

/** @copydoc mqttAbort */
void mqttAbort() {
  heartbeatSetSession(false);
  // Do not send DISCONNECT: the broker must emit the Last Will.
  transport.stop();
}

/** @copydoc mqttConnect */
bool mqttConnect() {
  heartbeatSetSession(false);
  char statusTopic[128], subTopic[128];
  topicBuild(statusTopic, sizeof(statusTopic), "status");
  Serial.printf("[MQTT] Conectando a %s:%u\n", MQTT_HOST, unsigned(MQTT_PORT));

  // Retained Last Will reports offline if the connection drops.
  if (!mqtt.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASSWORD, statusTopic, 1, true, "offline")) {
    Serial.printf("[MQTT] Falhou, rc=%d\n", mqtt.state());
    return false;
  }
  const char *subs[] = {"cmd", "set/threshold_a", "set/threshold_w", "central/hb"};
  for (const char *suffix : subs) {
    topicBuild(subTopic, sizeof(subTopic), suffix);
    if (!mqtt.subscribe(subTopic, 0)) {
      mqttAbort();
      return false;
    }
  }
  heartbeatSetSession(true);
  if (!mqttPublish("status", "online", true)) {
    mqttAbort();
    return false;
  }
  Serial.println("[MQTT] Conectado!");
  return true;
}

/** @copydoc mqttPublish */
bool mqttPublish(const char *suffix, const char *payload, bool retain) {
  char topic[128];
  if (!topicBuild(topic, sizeof(topic), suffix))
    return false;
  return mqtt.publish(topic, payload, retain); // PubSubClient uses QoS 0.
}

/** Serializes a snapshot and advances the per-boot publication sequence.
 * @param[in] s Sensor and detector snapshot.
 * @param[in] bootId Null-terminated boot identifier.
 * @param[out] json Destination buffer.
 * @param[in] jsonSize Capacity of json in bytes.
 * @return True if the complete JSON fits in the buffer.
 */
static uint32_t sequence = 0;

static bool buildSnapshotJson(const Snapshot &s, const char *bootId, char *json, size_t jsonSize) {
  ++sequence;
  char aText[24], wText[24], ageText[16];
  const bool valid =
      s.sensorOk && s.windowReady && s.state != State::CALIBRANDO && s.state != State::FALHA;
  if (valid) {
    snprintf(aText, sizeof(aText), "%.4f", s.aRms);
    snprintf(wText, sizeof(wText), "%.2f", s.wRms);
  } else {
    strlcpy(aText, "null", sizeof(aText));
    strlcpy(wText, "null", sizeof(wText));
  }
  if (s.centralAge == NEVER)
    strlcpy(ageText, "null", sizeof(ageText));
  else
    snprintf(ageText, sizeof(ageText), "%lu", static_cast<unsigned long>(s.centralAge));
  const int jsonLength =
      snprintf(json, jsonSize,
               "{\"boot_id\":\"%s\",\"seq\":%lu,\"uptime_ms\":%lu,\"state\":\"%s\","
               "\"a_rms_g\":%s,\"w_rms_dps\":%s,\"alarm\":%s,"
               "\"event_count\":%lu,\"gap_count\":%lu,\"sensor_ok\":%s,"
               "\"window_ready\":%s,\"threshold_a\":%.4f,\"threshold_w\":%.2f,"
               "\"central_ok\":%s,\"central_age_ms\":%s,"
               "\"fault\":\"%s\"}",
               bootId, static_cast<unsigned long>(sequence), static_cast<unsigned long>(s.uptime),
               stateName(s.state), aText, wText, s.alarm ? "true" : "false",
               static_cast<unsigned long>(s.eventCount), static_cast<unsigned long>(s.gapCount),
               s.sensorOk ? "true" : "false", s.windowReady ? "true" : "false", s.thresholdA,
               s.thresholdW, s.centralOk ? "true" : "false", ageText, s.fault);
  return jsonLength > 0 && static_cast<size_t>(jsonLength) < jsonSize;
}

/** @copydoc mqttPublishHeartbeat */
bool mqttPublishHeartbeat(const Snapshot &s, const char *bootId) {
  char json[320];
  ++sequence;
  const int length =
      snprintf(json, sizeof(json),
               "{\"boot_id\":\"%s\",\"seq\":%lu,\"uptime_ms\":%lu,\"state\":\"%s\","
               "\"alarm\":%s,\"event_count\":%lu,\"gap_count\":%lu,\"sensor_ok\":%s,"
               "\"central_ok\":%s}",
               bootId, static_cast<unsigned long>(sequence), static_cast<unsigned long>(s.uptime),
               stateName(s.state), s.alarm ? "true" : "false",
               static_cast<unsigned long>(s.eventCount), static_cast<unsigned long>(s.gapCount),
               s.sensorOk ? "true" : "false", s.centralOk ? "true" : "false");
  if (length <= 0 || static_cast<size_t>(length) >= sizeof(json))
    return false;
  return mqttPublish("heartbeat", json);
}

/** @copydoc mqttPublishTelemetry */
bool mqttPublishTelemetry(const Snapshot &s, const char *bootId) {
  char json[640];
  if (!buildSnapshotJson(s, bootId, json, sizeof(json)))
    return false;
  return mqttPublish("telemetry", json);
}

/** @copydoc mqttPublishStateChange */
bool mqttPublishStateChange(const Snapshot &s, const char *bootId) {
  // State and alarm are retained; the immediate heartbeat is not.
  return mqttPublish("alarm", s.alarm ? "1" : "0", true) &&
         mqttPublish("state", stateName(s.state), true) && mqttPublishHeartbeat(s, bootId);
}
