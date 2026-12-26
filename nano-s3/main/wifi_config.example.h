/*
 * Example Wi-Fi STA & Mosquitto MQTT configuration for XIAO ESP32S3 (nano-s3).
 *
 * Copy this file to wifi_config.h (which is git-ignored) and fill in your
 * local credentials before building:
 *
 *   cp main/wifi_config.example.h main/wifi_config.h
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANOVIB_WIFI_CONFIG_H_
#define NANOVIB_WIFI_CONFIG_H_

#define NANOVIB_STA_SSID   "YOUR_WIFI_SSID"
#define NANOVIB_STA_PASS   "YOUR_WIFI_PASSWORD"

#define NANOVIB_MQTT_URI   "mqtt://broker.hivemq.com:1883"
#define NANOVIB_MQTT_USER  ""
#define NANOVIB_MQTT_PASS  ""

#define NANOVIB_MQTT_TOPIC_PREFIX "nanovib"

#endif /* NANOVIB_WIFI_CONFIG_H_ */
