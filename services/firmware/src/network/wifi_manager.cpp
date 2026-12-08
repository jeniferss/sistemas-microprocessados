/** @file wifi_manager.cpp
 * Manages Wi-Fi connectivity and initiates clock synchronization for TLS.
 */
#include "wifi_manager.h"
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../../config.h"

/** @copydoc wifiBegin */
void wifiBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
}

/** @copydoc wifiConnected */
bool wifiConnected() {
  return WiFi.status() == WL_CONNECTED;
}

/** @copydoc wifiConnect */
void wifiConnect() {
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("[Wi-Fi] Conectando a %s\n", WIFI_SSID);
  uint32_t attempt = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - attempt >= 10000) {
      attempt = millis();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      Serial.println("[Wi-Fi] Tentando novamente...");
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  Serial.printf("[Wi-Fi] OK. IP: %s\n", WiFi.localIP().toString().c_str());
  Serial.printf("[WiFi] Status: %d\n", WiFi.status());

  Serial.print("[WiFi] IP: ");
  Serial.println(WiFi.localIP());

  Serial.print("[WiFi] Gateway: ");
  Serial.println(WiFi.gatewayIP());

  Serial.print("[WiFi] DNS: ");
  Serial.println(WiFi.dnsIP());

  Serial.printf("[WiFi] RSSI: %d dBm\n", WiFi.RSSI());
  // Start clock synchronization before TLS certificate validation.
  configTime(0, 0, "pool.ntp.org", "time.google.com");
}

/** @copydoc wifiClockSynced */
bool wifiClockSynced() {
  return time(nullptr) >= 1704067200;
}
