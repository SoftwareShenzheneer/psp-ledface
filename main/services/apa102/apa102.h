/*
 * APA102 / SK9822 / "107" addressable LED strip driver.
 *
 * These LEDs are clocked (clock + data, no tight timing) and each pixel is a
 * 32-bit frame:
 *
 *   byte 0: 0b111 + 5-bit global brightness   (0xE0 | brightness)
 *   byte 1: blue   (or red, see color-order Kconfig)
 *   byte 2: green
 *   byte 3: red    (or blue)
 *
 * A refresh sends: 32 bits of zero (start frame) + 4 bytes per LED
 * + a few zero bytes (end/latch frame).
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct apa102 *apa102_handle_t;

/** Create a strip using the menuconfig settings. */
esp_err_t apa102_new(apa102_handle_t *out);

/** Release the strip and free the SPI bus. */
esp_err_t apa102_del(apa102_handle_t strip);

/** Stage a single pixel's RGB color (0..255 each). Takes effect on refresh. */
esp_err_t apa102_set_pixel(apa102_handle_t strip, uint16_t index,
                           uint8_t r, uint8_t g, uint8_t b);

/** Stage the same RGB color for every pixel. */
esp_err_t apa102_set_all(apa102_handle_t strip, uint8_t r, uint8_t g, uint8_t b);

/** Set the 5-bit global brightness (0..31) applied to every pixel. */
esp_err_t apa102_set_brightness(apa102_handle_t strip, uint8_t brightness);

/** Stage black for every pixel. */
esp_err_t apa102_clear(apa102_handle_t strip);

/** Push the staged frame out over SPI. */
esp_err_t apa102_refresh(apa102_handle_t strip);

/** Number of pixels the strip was configured for. */
uint16_t apa102_num_pixels(apa102_handle_t strip);

#ifdef __cplusplus
}
#endif
