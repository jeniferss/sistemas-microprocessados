/** @file config.example.h
 * Template for local Wi-Fi, MQTT and CA certificate settings.
 * Copy to config.h and replace the placeholders before building.
 */
#pragma once

#define WIFI_SSID "NOME_DO_HOTSPOT"
#define WIFI_PASSWORD "SENHA_DO_HOTSPOT"

#define MQTT_HOST "IP_OU_HOSTNAME_DA_VPS"
#define MQTT_PORT 8883
#define MQTT_USER "boia01"
#define MQTT_PASSWORD "SENHA_CRIADA_NO_MOSQUITTO"
#define MQTT_PREFIX "sm/g01/boia01"
#define MQTT_CLIENT_ID "boia-01"

#define CENTRAL_TIMEOUT_MS 10000

static const char CA_CERT[] = R"EOF(
-----BEGIN CERTIFICATE-----
COLE_AQUI_O_CONTEUDO_DO_SEU_ca.crt
-----END CERTIFICATE-----
)EOF";
