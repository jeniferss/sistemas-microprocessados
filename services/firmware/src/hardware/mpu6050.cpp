/** @file mpu6050.cpp
 * Configures the MPU over I2C and converts raw readings to physical units.
 */
#include "mpu6050.h"
#include <Wire.h>

/** Reads consecutive sensor registers with a repeated-start transaction.
 * @param[in] reg Starting register address.
 * @param[out] dest Buffer for the received bytes.
 * @param[in] n Number of bytes to read.
 * @pre dest points to at least n writable bytes.
 * @return True if all bytes were received.
 */
static bool readRegisters(uint8_t reg, uint8_t *dest, uint8_t n) {
  Wire.beginTransmission(MPU);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0)
    return false; // Repeated-start transaction failed.
  if (Wire.requestFrom(MPU, n, true) != n) {
    while (Wire.available())
      Wire.read();
    return false;
  }
  for (uint8_t i = 0; i < n; ++i) {
    if (!Wire.available())
      return false;
    dest[i] = static_cast<uint8_t>(Wire.read());
  }
  return true;
}

/** Writes a sensor register.
 * @param[in] reg Register address.
 * @param[in] value Byte to write.
 * @return True if the I2C transaction succeeds.
 */
static bool writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(MPU);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission(true) == 0;
}

/** Converts big-endian two's-complement bytes to a signed sensor reading.
 * @param[in] hi Most significant byte.
 * @param[in] lo Least significant byte.
 * @return Signed 16-bit reading without relying on unsigned-to-signed overflow.
 */
static int16_t signedWord(uint8_t hi, uint8_t lo) {
  const uint16_t word = (static_cast<uint16_t>(hi) << 8) | lo;
  const int32_t value = word >= 0x8000u ? int32_t(word) - 65536 : word;
  return static_cast<int16_t>(value);
}

/** Identifies the sensor, writes its configuration and verifies the registers.
 * @return True if identification and register verification succeed.
 */
static bool initializeMpu() {
  uint8_t identity = 0;
  if (!readRegisters(0x75, &identity, 1)) {
    Serial.println("[MPU] Sem resposta lendo WHO_AM_I em 0x68.");
    Wire.beginTransmission(0x69);
    if (Wire.endTransmission() == 0)
      Serial.println("[MPU] Ha um dispositivo em 0x69; confira o pino AD0/endereco.");
    return false;
  }
  Serial.printf("[MPU] WHO_AM_I=0x%02X (%s)\n", identity,
                identity == 0x68   ? "MPU-6050"
                : identity == 0x70 ? "MPU-6500"
                                   : "nao reconhecido");
  // Both supported identities share the registers and scales used here.
  if (identity != 0x68 && identity != 0x70)
    return false;
  // PWR_MGMT_1: CLKSEL=1. GYRO_CONFIG: +/-500. ACCEL_CONFIG: +/-4 g.
  // CONFIG: DLPF=5 (approximately 10 Hz). SMPLRT_DIV: 1000/(1+19) = 50 Hz.
  const uint8_t regs[] = {0x6B, 0x1B, 0x1C, 0x1A, 0x19};
  const uint8_t values[] = {0x01, 0x08, 0x08, 0x05, 19};
  for (uint8_t i = 0; i < 5; ++i) {
    if (!writeRegister(regs[i], values[i])) {
      Serial.printf("[MPU] Falha gravando registrador 0x%02X.\n", regs[i]);
      return false;
    }
  }
  delay(100); // Only during setup, before sampling starts.
  // Verify scales because an incorrect configuration can look plausible.
  for (uint8_t i = 0; i < 5; ++i) {
    uint8_t value = 0;
    if (!readRegisters(regs[i], &value, 1)) {
      Serial.printf("[MPU] Falha lendo de volta o registrador 0x%02X.\n", regs[i]);
      return false;
    }
    if (value != values[i]) {
      Serial.printf("[MPU] Registrador 0x%02X: lido 0x%02X, esperado 0x%02X.\n", regs[i], value,
                    values[i]);
      return false;
    }
  }
  return true;
}

/** @copydoc mpuBegin */
bool mpuBegin() {
  Wire.begin(SDA_PIN, SCL_PIN, 100000);
  Wire.setTimeOut(10);
  return initializeMpu();
}

/** @copydoc readSample */
bool readSample(Sample &s) {
  uint8_t b[14];
  if (!readRegisters(0x3B, b, sizeof(b)))
    return false;
  s.ax = signedWord(b[0], b[1]) * (G0 / ACC_LSB_PER_G);
  s.ay = signedWord(b[2], b[3]) * (G0 / ACC_LSB_PER_G);
  s.az = signedWord(b[4], b[5]) * (G0 / ACC_LSB_PER_G);
  // Bytes 6 and 7 contain internal temperature, unused by the detector.
  s.gx = signedWord(b[8], b[9]) / GYR_LSB_PER_DPS;
  s.gy = signedWord(b[10], b[11]) / GYR_LSB_PER_DPS;
  s.gz = signedWord(b[12], b[13]) / GYR_LSB_PER_DPS;
  return true;
}
