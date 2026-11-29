/*
 * ledfx — settings + effects layer on top of the apa102 driver.
 *
 * Owns a persisted settings struct (NVS) and a FreeRTOS task that renders the
 * active effect to the strip. The GATT layer (and anything else) reads/writes
 * settings through this API; all apa102 access stays inside the render task so
 * the strip is never touched from two threads at once.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "apa102.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LEDFX_EFFECT_OFF = 0,
    LEDFX_EFFECT_SOLID,
    LEDFX_EFFECT_RAINBOW,
    LEDFX_EFFECT_BREATHING,
    LEDFX_EFFECT_PULSE,
    LEDFX_EFFECT_COUNT,   /* sentinel, not a valid effect */
} ledfx_effect_t;

typedef struct {
    bool power;            /* master on/off */
    uint8_t r, g, b;       /* solid color, 0..255 */
    uint8_t brightness;    /* APA102 global brightness, 0..31 */
    uint8_t effect;        /* ledfx_effect_t */
} ledfx_settings_t;

/** Bind to a strip and load persisted settings (or defaults). */
esp_err_t ledfx_init(apa102_handle_t strip);

/** Start the render task. */
esp_err_t ledfx_start(void);

/** Copy out the current settings. Thread-safe. */
esp_err_t ledfx_get_settings(ledfx_settings_t *out);

/** Replace settings, clamp to valid ranges, and persist to NVS. */
esp_err_t ledfx_set_settings(const ledfx_settings_t *in);

/** Restore factory defaults (and persist them). */
esp_err_t ledfx_reset_settings(void);

/* Field-level convenience setters (get + modify + persist). */
esp_err_t ledfx_set_power(bool on);
esp_err_t ledfx_set_color(uint8_t r, uint8_t g, uint8_t b);
esp_err_t ledfx_set_brightness(uint8_t brightness);
esp_err_t ledfx_set_effect(uint8_t effect);

#ifdef __cplusplus
}
#endif
