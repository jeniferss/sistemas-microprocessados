/** @file mqtt_topics.h
 * Build and compare MQTT topics under the configured prefix.
 */
#pragma once
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "../../config.h"

/** Validates the configured prefix at compile time.
 * @param[in] p Prefix with the same size as MQTT_PREFIX.
 * @pre p points to at least sizeof(MQTT_PREFIX) readable bytes.
 * @return False if the prefix contains a wildcard or an embedded NUL.
 */
constexpr bool validPrefix(const char *p) {
  for (size_t i = 0; i + 1 < sizeof(MQTT_PREFIX); ++i)
    if (p[i] == '\0' || p[i] == '+' || p[i] == '#')
      return false;
  return true;
}
static_assert(sizeof(MQTT_PREFIX) > 1 && sizeof(MQTT_PREFIX) <= 97,
              "MQTT_PREFIX deve ter de 1 a 96 bytes, sem curingas.");
static_assert(validPrefix(MQTT_PREFIX), "MQTT_PREFIX nao aceita +, # ou NUL.");

/** Builds a topic under the configured MQTT prefix.
 * @param[out] out Buffer receiving the null-terminated topic.
 * @param[in] size Capacity of out in bytes.
 * @param[in] suffix Null-terminated topic suffix.
 * @pre out is writable for size bytes and suffix is a valid string.
 * @return True if the complete topic fits; false on truncation or error.
 */
inline bool topicBuild(char *out, size_t size, const char *suffix) {
  const int n = snprintf(out, size, "%s/%s", MQTT_PREFIX, suffix);
  return n > 0 && static_cast<size_t>(n) < size;
}

/** Checks whether a topic matches a suffix under the configured prefix.
 * @param[in] topic Null-terminated received topic.
 * @param[in] suffix Null-terminated expected suffix.
 * @return True if the topic matches; false on mismatch or truncation.
 */
inline bool topicIs(const char *topic, const char *suffix) {
  char expected[128];
  return topicBuild(expected, sizeof(expected), suffix) && strcmp(topic, expected) == 0;
}
