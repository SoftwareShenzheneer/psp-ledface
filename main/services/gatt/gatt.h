/*
 * gatt — NimBLE GATT server exposing the LED settings to a companion app.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Initialize the NimBLE host, GAP/GATT services, and register the custom service. */
esp_err_t gatt_init(void);

/** Start the NimBLE host task (non-blocking). */
void gatt_start(void);

#ifdef __cplusplus
}
#endif
