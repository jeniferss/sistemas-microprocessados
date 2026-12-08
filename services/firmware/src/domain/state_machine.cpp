/** @file state_machine.cpp
 * Implements detector transitions, alarm persistence and command handling.
 */
#include "state_machine.h"
#include <math.h>
#include <string.h>

/** @copydoc stateName */
const char *stateName(State s) {
  switch (s) {
  case State::CALIBRANDO:
    return "CALIBRANDO";
  case State::DESARMADO:
    return "DESARMADO";
  case State::ESTABILIZANDO:
    return "ESTABILIZANDO";
  case State::VIGIANDO:
    return "VIGIANDO";
  case State::SUSPEITA:
    return "SUSPEITA";
  case State::ALARME:
    return "ALARME";
  default:
    return "FALHA";
  }
}

/** @copydoc opName */
const char *opName(Op op) {
  const char *names[] = {"ARM", "DISARM", "ACK", "TEST", "SET_A", "SET_W"};
  return names[static_cast<uint8_t>(op)];
}

/** @copydoc detectorSetState */
void detectorSetState(Detector &d, State s, uint32_t now) {
  d.state = s;
  d.stateSince = now;
  d.confirming = false;
}

/** @copydoc detectorLatchFault */
void detectorLatchFault(Detector &d, const char *reason, uint32_t now) {
  if (d.state != State::FALHA) {
    strlcpy(d.faultReason, reason, sizeof(d.faultReason));
    detectorSetState(d, State::FALHA, now);
    Serial.printf("FALHA: %s\n", reason);
  }
  // Preserve a previously latched alarm when entering a fault.
}

/** @copydoc detectorUpdate */
void detectorUpdate(Detector &d, float aRms, float wRms, bool windowReady, uint32_t now) {
  if (d.state == State::ESTABILIZANDO) {
    if (now - d.stateSince >= SETTLE_MS && windowReady)
      detectorSetState(d, State::VIGIANDO, now);
    return;
  }
  if (d.state != State::VIGIANDO && d.state != State::SUSPEITA)
    return;
  if (!windowReady)
    return;
  const bool high = aRms >= d.thresholdA || wRms >= d.thresholdW;
  const bool low = aRms < EXIT_FACTOR * d.thresholdA && wRms < EXIT_FACTOR * d.thresholdW;
  if (d.state == State::VIGIANDO && high)
    detectorSetState(d, State::SUSPEITA, now);
  if (d.state != State::SUSPEITA)
    return;
  if (low) {
    detectorSetState(d, State::VIGIANDO, now);
    return;
  }
  if (!high) {
    d.confirming = false;
    return;
  } // Between the entry and exit thresholds.
  if (!d.confirming) {
    d.confirming = true;
    d.confirmSince = now;
  }
  if (now - d.confirmSince >= CONFIRM_MS) {
    d.alarmLatched = true;
    ++d.eventCount;
    detectorSetState(d, State::ALARME, now);
  }
}

/** @copydoc detectorExpireTest */
void detectorExpireTest(Detector &d, uint32_t now) {
  if (d.testing && now - d.testSince >= TEST_MS)
    d.testing = false;
}

/** @copydoc detectorHandleCommand */
bool detectorHandleCommand(Detector &d, const Command &c, bool sensorOk, uint32_t now) {
  bool accepted = false;
  switch (c.op) {
  case Op::ARM:
    if (d.state == State::DESARMADO && sensorOk) {
      detectorSetState(d, State::ESTABILIZANDO, now);
      accepted = true;
    }
    break;
  case Op::DISARM:
    if (!d.alarmLatched && d.state != State::FALHA && d.state != State::CALIBRANDO) {
      detectorSetState(d, State::DESARMADO, now);
      accepted = true;
    }
    break;
  case Op::ACK:
    if (d.alarmLatched) {
      d.alarmLatched = false;
      d.testing = false;
      // Faults remain latched until restart, even after ACK.
      if (d.state != State::FALHA)
        detectorSetState(d, State::DESARMADO, now);
      accepted = true;
    }
    break;
  case Op::TEST:
    if (d.state != State::FALHA && d.state != State::CALIBRANDO) {
      d.testing = true;
      d.testSince = now;
      accepted = true;
    }
    break;
  case Op::SET_A:
    if (d.state == State::DESARMADO && isfinite(c.value) && c.value >= THRESHOLD_A_MIN &&
        c.value <= THRESHOLD_A_MAX) {
      d.thresholdA = c.value;
      accepted = true;
    }
    break;
  case Op::SET_W:
    if (d.state == State::DESARMADO && isfinite(c.value) && c.value >= THRESHOLD_W_MIN &&
        c.value <= THRESHOLD_W_MAX) {
      d.thresholdW = c.value;
      accepted = true;
    }
    break;
  }
  return accepted;
}
