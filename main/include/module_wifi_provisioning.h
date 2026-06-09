#ifndef _MODULE_WIFI_PROVISIONING_H_
#define _MODULE_WIFI_PROVISIONING_H_
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

bool initialize_wifi_provisioning();
bool wifi_is_ap_mode();
void wifi_get_soft_ap_ssid(char *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
