/** @file network_task.cpp
 * Runs Wi-Fi and MQTT communication independently of sensor acquisition.
 */
#include "network_task.h"
#include <Arduino.h>
#include <stdio.h>
#include <esp_random.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sensor_task.h"
#include "../domain/state_machine.h"
#include "../domain/telemetry.h"
#include "../network/wifi_manager.h"
#include "../network/mqtt_client.h"
#include "../../config.h"

// Only the network task accesses this identifier for the current boot.
static char bootId[17] = "0000000000000000";
constexpr uint32_t HEARTBEAT_MS = 5000;

/** Aborts the MQTT session and blocks until Wi-Fi reconnects. */
static void reconnectWifi() {
  mqttAbort();
  wifiConnect();
}

/** Runs the network loop, forwarding acknowledgements and publishing snapshots.
 * @param[in] parameter Unused FreeRTOS task parameter.
 */
static void networkTask(void *parameter) {
  (void)parameter;
  wifiBegin();
  if (!mqttBegin()) {
    vTaskDelete(nullptr);
    return;
  }
  reconnectWifi();
  snprintf(bootId, sizeof(bootId), "%08lx%08lx", static_cast<unsigned long>(esp_random()),
           static_cast<unsigned long>(esp_random()));
  uint32_t heartbeatAt = 0;
  State lastState = State::CALIBRANDO;
  bool lastAlarm = false, firstPublish = true;
  float lastThresholdA = 0, lastThresholdW = 0;
  for (;;) {
    if (!wifiConnected())
      reconnectWifi();
    if (!wifiClockSynced()) {
      Serial.println("[NTP] Aguardando sincronizacao do relogio...");
      vTaskDelay(pdMS_TO_TICKS(3000));
      continue;
    }
    if (!mqttConnected()) {
      if (!mqttConnect()) {
        vTaskDelay(pdMS_TO_TICKS(3000));
        continue;
      }
      firstPublish = true;
    }
    if (!mqttLoop()) {
      mqttAbort();
      continue;
    }
    Ack ack;
    while (mqttConnected() && sensorReceiveAck(ack)) {
      if (!mqttPublish("ack", ack.text))
        mqttAbort();
    }
    const Snapshot s = sensorReadSnapshot();
    const bool changed = s.state != lastState || s.alarm != lastAlarm;
    const bool stateEvent = firstPublish || changed;
    const bool thresholdsChanged = s.thresholdA != lastThresholdA || s.thresholdW != lastThresholdW;
    if (mqttConnected() && (firstPublish || changed || millis() - heartbeatAt >= HEARTBEAT_MS)) {
      const bool published =
          (stateEvent ? mqttPublishStateChange(s, bootId) : mqttPublishHeartbeat(s, bootId)) &&
          (!stateEvent || mqttPublishTelemetry(s, bootId));
      if (published) {
        firstPublish = false;
        heartbeatAt = millis();
        lastState = s.state;
        lastAlarm = s.alarm;
        if (stateEvent) {
          lastThresholdA = s.thresholdA;
          lastThresholdW = s.thresholdW;
        }
        Serial.printf("[MQTT] %s/heartbeat | %s | sensor=%s\n", MQTT_PREFIX, stateName(s.state),
                      s.sensorOk ? "OK" : "FALHA");
      } else
        mqttAbort();
    }
    if (mqttConnected() && !stateEvent && thresholdsChanged) {
      if (mqttPublishTelemetry(s, bootId)) {
        lastThresholdA = s.thresholdA;
        lastThresholdW = s.thresholdW;
      } else
        mqttAbort();
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

/** @copydoc networkTaskStart */
bool networkTaskStart() {
  if (!sensorQueuesReady())
    return false;
  if (xTaskCreatePinnedToCore(networkTask, "mqtt", 8192, nullptr, 1, nullptr, 0) != pdPASS) {
    sensorLatchFault("memoria_tarefa_rede");
    return false;
  }
  return true;
}
