/** @file heartbeat.cpp
 * Validates wall-station heartbeats and tracks freshness per MQTT session.
 */
#include "heartbeat.h"
#include "../domain/telemetry.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../../config.h"

#ifndef CENTRAL_TIMEOUT_MS
#define CENTRAL_TIMEOUT_MS 10000
#endif

static_assert(CENTRAL_TIMEOUT_MS > 0 && CENTRAL_TIMEOUT_MS <= 0x7FFFFFFFu &&
                  CENTRAL_TIMEOUT_MS == static_cast<uint32_t>(CENTRAL_TIMEOUT_MS),
              "CENTRAL_TIMEOUT_MS deve estar entre 1 e 2147483647 ms.");

struct CentralLink {
  uint32_t lastBeat, session;
  bool seen, mqttUp;
};

// These fields form one record and must be read together under the mutex.
static portMUX_TYPE centralMux = portMUX_INITIALIZER_UNLOCKED;
static CentralLink sharedCentral = {};

/** @copydoc heartbeatSetSession */
void heartbeatSetSession(bool mqttUp) {
  portENTER_CRITICAL(&centralMux);
  if (sharedCentral.mqttUp != mqttUp) {
    sharedCentral.mqttUp = mqttUp;
    sharedCentral.seen = false; // Require a heartbeat in the current session.
    ++sharedCentral.session;
  }
  portEXIT_CRITICAL(&centralMux);
}

/** Advances a JSON cursor over whitespace.
 * @param[in,out] p Cursor into a null-terminated string.
 */
static void skipJsonSpaces(const char *&p) {
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
    ++p;
}

/** Checks whether the cursor starts with a literal.
 * @param[in] p Cursor into a null-terminated string.
 * @param[in] literal Null-terminated literal to match.
 * @return True if all literal characters match.
 */
static bool literalAt(const char *p, const char *literal) {
  for (size_t i = 0; literal[i] != '\0'; ++i)
    if (p[i] != literal[i])
      return false;
  return true;
}

/** Validates the central's timestamp and enabled-audio JSON fields.
 * This is not authentication or proof that the speaker is audible.
 * @param[in] text Null-terminated JSON payload.
 * @return True if exactly the expected fields are valid, in either order.
 */
static bool validHeartbeatText(const char *text) {
  const char *p = text;
  skipJsonSpaces(p);
  if (*p++ != '{')
    return false;
  bool haveTime = false, haveAudio = false;
  for (uint8_t field = 0; field < 2; ++field) {
    skipJsonSpaces(p);
    bool timeField = false;
    if (literalAt(p, "\"t\"")) {
      timeField = true;
      p += 3;
    } else if (literalAt(p, "\"audio\""))
      p += 7;
    else
      return false;
    skipJsonSpaces(p);
    if (*p++ != ':')
      return false;
    skipJsonSpaces(p);
    if (timeField) {
      if (haveTime || *p < '0' || *p > '9')
        return false;
      haveTime = true;
      const bool zero = *p == '0';
      uint64_t timestamp = 0;
      uint8_t digits = 0;
      while (*p >= '0' && *p <= '9') {
        if (++digits > 16 || (zero && digits > 1))
          return false;
        timestamp = timestamp * 10 + static_cast<uint8_t>(*p++ - '0');
        if (timestamp > 9007199254740991ULL)
          return false;
      }
    } else {
      if (haveAudio || !literalAt(p, "true"))
        return false;
      haveAudio = true;
      p += 4;
    }
    skipJsonSpaces(p);
    if (*p++ != (field == 0 ? ',' : '}'))
      return false;
  }
  skipJsonSpaces(p);
  return *p == '\0' && haveTime && haveAudio;
}

/** Validates bounded heartbeat bytes before parsing them as JSON.
 * @param[in] payload Message bytes.
 * @param[in] length Number of readable bytes.
 * @return True if the payload matches the heartbeat contract.
 */
static bool validHeartbeat(const uint8_t *payload, unsigned int length) {
  if (length == 0 || length > 96)
    return false;
  char text[97];
  for (unsigned int i = 0; i < length; ++i) {
    if (payload[i] == 0)
      return false;
    text[i] = static_cast<char>(payload[i]);
  }
  text[length] = '\0';
  return validHeartbeatText(text);
}

/** @copydoc heartbeatReceive */
void heartbeatReceive(const uint8_t *payload, unsigned int length) {
  // Measure age using the local clock rather than comparing device clocks.
  if (!validHeartbeat(payload, length))
    return;
  const uint32_t receivedAt = millis();
  portENTER_CRITICAL(&centralMux);
  if (sharedCentral.mqttUp) {
    sharedCentral.lastBeat = receivedAt;
    sharedCentral.seen = true;
  }
  portEXIT_CRITICAL(&centralMux);
}

/** @copydoc heartbeatCheck */
CentralStatus heartbeatCheck() {
  static uint32_t observedBeat = 0, observedSession = 0;
  static bool expired = true;
  portENTER_CRITICAL(&centralMux);
  const CentralLink link = sharedCentral;
  portEXIT_CRITICAL(&centralMux);
  // Read the clock after copying the record to avoid unsigned age underflow.
  const uint32_t checkNow = millis();
  if (!link.mqttUp || !link.seen) {
    expired = true;
    return {false, NEVER};
  }
  if (link.session != observedSession || link.lastBeat != observedBeat) {
    observedSession = link.session;
    observedBeat = link.lastBeat;
    expired = false;
  }
  const uint32_t age = checkNow - link.lastBeat;
  if (age >= CENTRAL_TIMEOUT_MS)
    expired = true;
  // An expired heartbeat stays expired across millis() wraparound.
  return {!expired, age};
}
