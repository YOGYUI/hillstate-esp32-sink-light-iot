#ifndef _DEFINES_H_
#define _DEFINES_H_
#pragma once

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "0.0.1"
#endif

/* define default GPIO Pin Numbers */
#define DEFAULT_GPIO_PIN_STATE 22
#define DEFAULT_GPIO_PIN_CTRL 23
#define CTRL_SIG_TOGGLE_INTERVAL_MS 200

/* define default MQTT broker info  */
#define DEFAULT_MQTT_BROKER_URI "mqtt://127.0.0.1"
#define DEFAULT_MQTT_BROKER_PORT 1883
#define DEFAULT_MQTT_BROKER_USERNAME "username"
#define DEFAULT_MQTT_BROKER_PASSWORD "password"
#define DEFAULT_MQTT_BROKER_CLIENT_ID "esp32-sink-light-iot"

/* define default MQTT topic */
#define DEFAULT_MQTT_PUBLISH_TOPIC_DEVICE "home/hillstate/sinklight/state"
#define DEFAULT_MQTT_SUBSCRIBE_TOPIC_DEVICE "home/hillstate/sinklight/command"

#define DEFAULT_SOFT_AP_SSID_PREFIX "Yogyui-SinkLight-"
#define DEFAULT_SOFT_AP_PASSWORD    "12345678"

#endif