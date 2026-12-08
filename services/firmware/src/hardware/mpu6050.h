/** @file mpu6050.h
 * MPU sensor configuration, physical units and sample acquisition.
 */
#pragma once
#include <Arduino.h>

// ESP32 WROOM-32 I2C pins.
constexpr uint8_t SDA_PIN = 21;
constexpr uint8_t SCL_PIN = 22;

constexpr uint8_t MPU = 0x68;            // AD0 held low.
constexpr float G0 = 9.80665f;           // Standard gravity in m/s^2.
constexpr float ACC_LSB_PER_G = 8192.0f; // +/-4 g
constexpr float GYR_LSB_PER_DPS = 65.5f; // +/-500 degrees/s.

struct Sample {
  // Acceleration in m/s^2 and angular velocity in degrees per second.
  float ax, ay, az, gx, gy, gz;
};

/** Initializes the I2C bus and configures the sensor.
 * @return False on I2C, identity, configuration or register verification
 *         failure; true on success.
 */
bool mpuBegin();
/** Reads a coherent sensor sample in a single register transaction.
 * @param[out] s Sample, updated only after the entire block is received.
 * @return True on success, false on I2C failure.
 */
bool readSample(Sample &s);
