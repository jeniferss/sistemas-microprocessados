/** @file wifi_manager.h
 * Wi-Fi connection and clock readiness for TLS.
 */
#pragma once

/** Configures station mode and automatic Wi-Fi reconnection. */
void wifiBegin();
/** Checks the current Wi-Fi link.
 * @return True when connected to an access point.
 */
bool wifiConnected();
/** Blocks until Wi-Fi connects, then starts NTP clock synchronization.
 * This runs in the network task and does not wait for NTP to finish.
 */
void wifiConnect();
/** Checks whether the system clock has reached the minimum valid TLS date.
 * @return True when the system time is at least 2024-01-01 UTC.
 */
bool wifiClockSynced();
