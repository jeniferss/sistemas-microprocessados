/** @file rms.h
 * Rolling acceleration and angular velocity RMS calculation.
 */
#pragma once
#include <Arduino.h>
#include "../hardware/mpu6050.h"
#include "calibration.h"

constexpr uint32_t WINDOW = 50; // One-second RMS window at 50 Hz.

// Incremental sums of squares reduce cancellation when old samples are removed.
struct RmsWindow {
  float aWindow[WINDOW] = {}, wWindow[WINDOW] = {};
  double sumA2 = 0, sumW2 = 0;
  float aRms = 0, wRms = 0;
  uint32_t pos = 0, count = 0;
};

/** Adds a sample and updates the rolling RMS values.
 * @param[in,out] w Window and accumulated squared values to update.
 * @param[in] s Sensor sample.
 * @param[in] b Stationary calibration baseline.
 * @post w contains acceleration RMS in g and angular speed RMS in degrees/s.
 */
void rmsPush(RmsWindow &w, const Sample &s, const Baseline &b);
/** Checks whether the RMS window is full.
 * @param[in] w Window to inspect.
 * @return True once WINDOW samples have been accumulated.
 */
inline bool rmsReady(const RmsWindow &w) {
  return w.count == WINDOW;
}
