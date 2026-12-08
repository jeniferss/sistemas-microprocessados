/** @file calibration.cpp
 * Calculates a stationary reference and gyroscope bias for the sensor.
 */
#include "calibration.h"
#include <math.h>

/** Number of stationary samples required, approximately six seconds at 50 Hz. */
constexpr uint32_t CAL_SAMPLES = 300;

static uint32_t calCount = 0;
static double calMean[4] = {}, calM2[4] = {};

/** Accumulates a sample and validates the stationary calibration.
 *
 * Welford's algorithm tracks the mean and variance of acceleration magnitude
 * and each angular velocity axis without storing all samples. Accumulated
 * state persists for the lifetime of the firmware.
 *
 * @param[in] s Acceleration and angular velocity sample.
 * @param[out] out Baseline written only if calibration succeeds.
 * @return IN_PROGRESS before 300 samples, INVALID if gravity or motion
 *         exceeds the permitted limits, or DONE when out has been populated.
 */
CalibrationResult calibrationFeed(const Sample &s, Baseline &out) {
  const float normG = sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az) / G0;
  const double x[] = {normG, s.gx, s.gy, s.gz};
  ++calCount;
  for (uint8_t j = 0; j < 4; ++j) {
    const double delta = x[j] - calMean[j];
    calMean[j] += delta / calCount;
    calM2[j] += delta * (x[j] - calMean[j]);
  }
  if (calCount < CAL_SAMPLES)
    return CalibrationResult::IN_PROGRESS;
  // Reject calibration when gravity or motion is inconsistent with rest.
  const float sigmaA = sqrt(calM2[0] / (CAL_SAMPLES - 1));
  float maxSigmaW = 0;
  for (uint8_t j = 1; j < 4; ++j)
    maxSigmaW = fmaxf(maxSigmaW, sqrt(calM2[j] / (CAL_SAMPLES - 1)));
  const float meanW =
      sqrt(calMean[1] * calMean[1] + calMean[2] * calMean[2] + calMean[3] * calMean[3]);
  if (calMean[0] < 0.8 || calMean[0] > 1.2 || sigmaA > 0.03f || maxSigmaW > 2.0f || meanW > 10.0f)
    return CalibrationResult::INVALID;
  out.referenceG = calMean[0];
  out.biasX = calMean[1];
  out.biasY = calMean[2];
  out.biasZ = calMean[3];
  Serial.printf("Calibrado: ref=%.4f g; bias=(%.2f, %.2f, %.2f) gr/s\n", out.referenceG, out.biasX,
                out.biasY, out.biasZ);
  return CalibrationResult::DONE;
}
