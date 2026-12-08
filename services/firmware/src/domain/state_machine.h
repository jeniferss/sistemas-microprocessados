/** @file state_machine.h
 * Detector states, commands and alarm transition interface.
 */
#pragma once
#include <Arduino.h>
#include "thresholds.h"

enum class State : uint8_t {
  CALIBRANDO,
  DESARMADO,
  ESTABILIZANDO,
  VIGIANDO,
  SUSPEITA,
  ALARME,
  FALHA
};
enum class Op : uint8_t { ARM, DISARM, ACK, TEST, SET_A, SET_W };
struct Command {
  Op op;
  float value;
};

struct Detector {
  State state = State::CALIBRANDO;
  uint32_t stateSince = 0, confirmSince = 0, testSince = 0;
  uint32_t eventCount = 0;
  bool confirming = false, testing = false, alarmLatched = false;
  float thresholdA = DEFAULT_THRESHOLD_A, thresholdW = DEFAULT_THRESHOLD_W;
  char faultReason[40] = "";
};

/** Returns the MQTT/display name of a state.
 * @param[in] s State to name.
 * @return State name; unrecognized states map to FALHA.
 */
const char *stateName(State s);
/** Returns the name of a command operation.
 * @param[in] op Operation to name.
 * @pre op is a defined Op value.
 * @return Operation name.
 */
const char *opName(Op op);
/** Changes the detector state and restarts its state and confirmation timing.
 * @param[in,out] d Detector to update.
 * @param[in] s New state.
 * @param[in] now Current uptime in milliseconds.
 */
void detectorSetState(Detector &d, State s, uint32_t now);
/** Latches a fault, preserving any existing fault or latched alarm.
 * @param[in,out] d Detector to update.
 * @param[in] reason Null-terminated fault description to copy.
 * @param[in] now Current uptime in milliseconds.
 * @pre reason points to a valid null-terminated string.
 */
void detectorLatchFault(Detector &d, const char *reason, uint32_t now);
/** Advances the detector from one RMS observation.
 * Confirmation requires a continuous threshold crossing; alarms remain
 * latched until acknowledged.
 * @param[in,out] d Detector to update.
 * @param[in] aRms Acceleration RMS in g.
 * @param[in] wRms Angular velocity RMS in degrees per second.
 * @param[in] windowReady Whether the RMS window is full.
 * @param[in] now Current uptime in milliseconds.
 */
void detectorUpdate(Detector &d, float aRms, float wRms, bool windowReady, uint32_t now);
/** Ends an active LED test after its configured duration.
 * @param[in,out] d Detector whose test state is updated.
 * @param[in] now Current uptime in milliseconds.
 */
void detectorExpireTest(Detector &d, uint32_t now);
/** Applies a command if allowed by the current detector state.
 * @param[in,out] d Detector to update.
 * @param[in] c Command and optional threshold value.
 * @param[in] sensorOk Whether sensor readings are valid.
 * @param[in] now Current uptime in milliseconds.
 * @return True if accepted; threshold changes require DESARMADO.
 */
bool detectorHandleCommand(Detector &d, const Command &c, bool sensorOk, uint32_t now);
