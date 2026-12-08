/** @file thresholds.h
 * Default alarm thresholds, persistence durations and allowed ranges.
 */
#pragma once
#include <Arduino.h>

constexpr float DEFAULT_THRESHOLD_A = 0.15f; // g
constexpr float DEFAULT_THRESHOLD_W = 30.0f; // degrees/s
constexpr float EXIT_FACTOR = 0.6f;          // Hysteresis exit factor.
constexpr uint32_t SETTLE_MS = 3000;         // Stabilization after ARM.
constexpr uint32_t CONFIRM_MS = 3000;        // Continuous alarm persistence.
constexpr uint32_t TEST_MS = 2000;           // LED test duration.

constexpr float THRESHOLD_A_MIN = 0.03f;
constexpr float THRESHOLD_A_MAX = 1.0f;
constexpr float THRESHOLD_W_MIN = 5.0f;
constexpr float THRESHOLD_W_MAX = 300.0f;
