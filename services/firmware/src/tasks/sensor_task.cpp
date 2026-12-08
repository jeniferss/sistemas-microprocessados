/** @file sensor_task.cpp
 * Samples the sensor, advances the detector and exchanges data with networking.
 */
#include "sensor_task.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "../hardware/mpu6050.h"
#include "../hardware/led.h"
#include "../hardware/button.h"
#include "../processing/calibration.h"
#include "../processing/rms.h"
#include "../network/heartbeat.h"

constexpr uint32_t SAMPLE_MS = 20; // 50 samples per second.

static Detector detector;
static Baseline baseline;
static RmsWindow rms;
static bool sensorOk = false, sensorInitialized = false;
static uint32_t gapCount = 0;
static QueueHandle_t commands = nullptr, acknowledgements = nullptr;
static portMUX_TYPE snapshotMux = portMUX_INITIALIZER_UNLOCKED;
static Snapshot sharedSnapshot = {};

/** Queues an acknowledgement without blocking sensor acquisition.
 * @param[in] text Null-terminated response copied into the acknowledgement.
 */
static void emitAck(const char *text) {
  Ack ack = {};
  strlcpy(ack.text, text, sizeof(ack.text));
  // Never block acquisition if the network task does not drain the queue.
  if (acknowledgements)
    xQueueSend(acknowledgements, &ack, 0);
  // Serial/USB can block, so acknowledgements leave through the network task.
}

/** Applies a detector command and queues a response for remote commands.
 * @param[in] c Command to apply.
 * @param[in] now Current uptime in milliseconds.
 * @param[in] remote Whether an MQTT acknowledgement is required.
 */
static void runCommand(const Command &c, uint32_t now, bool remote) {
  const bool accepted = detectorHandleCommand(detector, c, sensorOk, now);
  if (remote) {
    char result[64];
    snprintf(result, sizeof(result), "%s:%s", accepted ? "accepted" : "rejected", opName(c.op));
    emitAck(result);
  }
}

/** Copies current sensor and detector data into the shared snapshot.
 * @param[in] now Current uptime in milliseconds.
 * @param[in] central Current wall-station heartbeat status.
 */
static void writeSnapshot(uint32_t now, CentralStatus central) {
  Snapshot s = {};
  s.state = detector.state;
  s.uptime = now;
  s.eventCount = detector.eventCount;
  s.gapCount = gapCount;
  s.aRms = rms.aRms;
  s.wRms = rms.wRms;
  s.thresholdA = detector.thresholdA;
  s.thresholdW = detector.thresholdW;
  s.alarm = detector.alarmLatched;
  s.sensorOk = sensorOk;
  s.windowReady = rmsReady(rms);
  s.centralOk = central.ok;
  s.centralAge = central.age;
  strlcpy(s.fault, detector.faultReason, sizeof(s.fault));
  portENTER_CRITICAL(&snapshotMux); // Keep the critical section to the copy.
  sharedSnapshot = s;
  portEXIT_CRITICAL(&snapshotMux);
}

/** @copydoc sensorBegin */
void sensorBegin() {
  commands = xQueueCreate(8, sizeof(Command));
  acknowledgements = xQueueCreate(8, sizeof(Ack));
  if (!commands || !acknowledgements)
    detectorLatchFault(detector, "memoria_filas", millis());
  sensorInitialized = mpuBegin();
  sensorOk = sensorInitialized;
  if (!sensorInitialized)
    detectorLatchFault(detector, "inicializacao_mpu", millis());
  detector.stateSince = millis();
  writeSnapshot(millis(), heartbeatCheck());
}

/** @copydoc sensorLatchFault */
void sensorLatchFault(const char *reason) {
  detectorLatchFault(detector, reason, millis());
}

/** @copydoc sensorQueuesReady */
bool sensorQueuesReady() {
  return commands && acknowledgements;
}

/** @copydoc sensorEnqueueCommand */
bool sensorEnqueueCommand(const Command &c) {
  return commands && xQueueSend(commands, &c, 0) == pdTRUE;
}

/** @copydoc sensorReceiveAck */
bool sensorReceiveAck(Ack &ack) {
  return acknowledgements && xQueueReceive(acknowledgements, &ack, 0) == pdTRUE;
}

/** @copydoc sensorReadSnapshot */
Snapshot sensorReadSnapshot() {
  portENTER_CRITICAL(&snapshotMux);
  Snapshot copy = sharedSnapshot;
  portEXIT_CRITICAL(&snapshotMux);
  return copy;
}

/** @copydoc sensorStep */
void sensorStep() {
  static TickType_t nextWake = xTaskGetTickCount();
  static uint32_t previousSample = 0;
  const uint32_t now = millis();
  if (previousSample != 0 && now - previousSample > 30)
    ++gapCount;
  previousSample = now;

  Sample sample;
  sensorOk = sensorInitialized && readSample(sample);
  if (!sensorOk) {
    detectorLatchFault(detector, "leitura_i2c", now);
  } else if (detector.state == State::CALIBRANDO) {
    switch (calibrationFeed(sample, baseline)) {
    case CalibrationResult::DONE:
      detectorSetState(detector, State::DESARMADO, now);
      break;
    case CalibrationResult::INVALID:
      detectorLatchFault(detector, "calibracao_invalida", now);
      break;
    default:
      break;
    }
  } else if (detector.state != State::FALHA) {
    rmsPush(rms, sample, baseline);
  }

  Command command;
  if (commands) {
    // Bound command processing even under continuous traffic.
    for (uint8_t i = 0; i < 8 && xQueueReceive(commands, &command, 0) == pdTRUE; ++i)
      runCommand(command, now, true);
  }

  const ButtonEvent button = buttonPoll(now);
  if (button == ButtonEvent::SHORT_PRESS)
    runCommand({Op::ARM, 0}, now, false);
  else if (button == ButtonEvent::LONG_PRESS)
    runCommand({Op::ACK, 0}, now, false);

  detectorUpdate(detector, rms.aRms, rms.wRms, rmsReady(rms), now);
  const CentralStatus central = heartbeatCheck();
  detectorExpireTest(detector, now);
  ledUpdate(detector.state, detector.testing, detector.alarmLatched, now);
  writeSnapshot(now, central);

  const TickType_t current = xTaskGetTickCount();
  if (current - nextWake >= pdMS_TO_TICKS(SAMPLE_MS))
    nextWake = current;
  vTaskDelayUntil(&nextWake, pdMS_TO_TICKS(SAMPLE_MS));
}
