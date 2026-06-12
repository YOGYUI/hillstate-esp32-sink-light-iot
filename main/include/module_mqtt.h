#ifndef _MODULE_MQTT_H_
#define _MODULE_MQTT_H_
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

bool initialize_mqtt();
bool mqtt_publish_current_state(int state);
bool send_control_command(int state);
bool mqtt_is_connected();

#ifdef __cplusplus
}
#endif
#endif