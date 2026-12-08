/** @file network_task.h
 * Network task creation interface.
 */
#pragma once

/** Starts the network task on ESP32 core 0.
 * @return True on success; false if queues are unavailable or task creation
 *         fails. Task creation failure latches a detector fault.
 */
bool networkTaskStart();
