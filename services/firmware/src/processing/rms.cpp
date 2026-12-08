/** @file rms.cpp
 * Maintains rolling RMS measurements from calibrated sensor samples.
 */
#include "rms.h"
#include <math.h>

/** @copydoc rmsPush */
void rmsPush(RmsWindow &w, const Sample &s, const Baseline &b) {
  const float normG = sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az) / G0;
  const float u = normG - b.referenceG;
  const float gx = s.gx - b.biasX, gy = s.gy - b.biasY, gz = s.gz - b.biasZ;
  const float a2 = u * u, w2 = gx * gx + gy * gy + gz * gz;
  w.sumA2 += static_cast<double>(a2) - w.aWindow[w.pos];
  w.sumW2 += static_cast<double>(w2) - w.wWindow[w.pos];
  w.aWindow[w.pos] = a2;
  w.wWindow[w.pos] = w2;
  w.pos = (w.pos + 1) % WINDOW;
  if (w.count < WINDOW)
    ++w.count;
  w.aRms = sqrt(fmax(0.0, w.sumA2) / w.count); // Clamp negative rounding error.
  w.wRms = sqrt(fmax(0.0, w.sumW2) / w.count);
}
