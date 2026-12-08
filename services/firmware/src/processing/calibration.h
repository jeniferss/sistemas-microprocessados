/** @file calibration.h
 * Stationary sensor calibration and baseline data.
 */
#pragma once
#include <Arduino.h>
#include "../hardware/mpu6050.h"

struct Baseline {
  float referenceG = 1.0f, biasX = 0, biasY = 0, biasZ = 0;
};

enum class CalibrationResult : uint8_t { IN_PROGRESS, DONE, INVALID };

/** Accumulates a sample for stationary calibration using Welford's algorithm.
 * Internal accumulation persists for the lifetime of the firmware.
 * @param[in] s Sensor sample.
 * @param[out] out Baseline, written only on successful completion.
 * @return IN_PROGRESS until 300 samples, INVALID on excessive movement or
 *         invalid gravity, or DONE when the baseline has been written.
 */
CalibrationResult calibrationFeed(const Sample &s, Baseline &out);
