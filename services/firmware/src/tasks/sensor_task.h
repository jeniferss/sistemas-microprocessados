/** @file sensor_task.h
 * Sensor acquisition and thread-safe network-task communication.
 */
#pragma once
#include "../domain/state_machine.h"
#include "../domain/telemetry.h"

/** Initializes the sensor, detector queues and shared snapshot.
 * Failures are latched in the detector.
 */
void sensorBegin();
/** Performs one acquisition, processes queued commands and updates outputs.
 * Called by Arduino loop(); paces sampling using the FreeRTOS tick clock.
 */
void sensorStep();
/** Latches a detector fault from a null-terminated reason.
 * @param[in] reason Fault description copied into detector state.
 * @pre reason points to a valid null-terminated string.
 */
void sensorLatchFault(const char *reason);
/** Checks whether command and acknowledgement queues were allocated.
 * @return True when both queues are ready.
 */
bool sensorQueuesReady();

/** Attempts to enqueue a remote command without blocking acquisition.
 * @param[in] c Command copied into the queue.
 * @return True if queued, false if the queue is unavailable or full.
 */
bool sensorEnqueueCommand(const Command &c);
/** Attempts to receive one command acknowledgement without blocking.
 * @param[out] ack Receives the acknowledgement when one is available.
 * @return True if an acknowledgement was received.
 */
bool sensorReceiveAck(Ack &ack);
/** Copies the latest sensor snapshot under a critical section.
 * @return A coherent copy of the most recently published snapshot.
 */
Snapshot sensorReadSnapshot();
