#include <stdlib.h>
#include <string.h>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "driver/spi_master.h"
#include "sdkconfig.h"

#include "apa102.h"

static const char *TAG = "apa102";

/* The APA102 strip has no chip-select line; we just clock out the frame. */
#define APA102_HOST        SPI2_HOST
#define APA102_START_BYTES 4

#if defined(CONFIG_APA102_COLOR_ORDER_RGB)
#define APA102_WIRE_IS_BGR 0
#else
#define APA102_WIRE_IS_BGR 1
#endif

struct apa102 {
    spi_device_handle_t spi;
    uint16_t num_leds;
    uint8_t brightness;   /* 0..31 */
    uint8_t *frame;       /* full transmit buffer: start + pixels + end */
    size_t frame_len;
    uint8_t *pixels;      /* points to the per-pixel region inside frame */
    size_t end_bytes;
};

/* APA102 end/latch frame: at least 32 bits of zero, i.e. ceil(n/16) bytes
 * rounded up, but never fewer than 4 bytes. Extra zero bytes are harmless. */
static size_t end_frame_bytes_for(uint16_t n)
{
    size_t b = (n + 15u) / 16u;
    return b < 4 ? 4 : b;
}

esp_err_t apa102_new(apa102_handle_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    apa102_handle_t s = calloc(1, sizeof(*s));
    if (s == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s->num_leds = CONFIG_APA102_NUM_LEDS;
    s->brightness = CONFIG_APA102_GLOBAL_BRIGHTNESS;
    s->end_bytes = end_frame_bytes_for(s->num_leds);
    s->frame_len = APA102_START_BYTES + 4u * s->num_leds + s->end_bytes;

    s->frame = heap_caps_malloc(s->frame_len, MALLOC_CAP_DMA);
    if (s->frame == NULL) {
        free(s);
        return ESP_ERR_NO_MEM;
    }
    memset(s->frame, 0, s->frame_len); /* zeros the start and end frames once */
    s->pixels = s->frame + APA102_START_BYTES;

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = CONFIG_APA102_DATA_GPIO,
        .miso_io_num = -1,
        .sclk_io_num = CONFIG_APA102_CLK_GPIO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = s->frame_len,
    };

    esp_err_t err = spi_bus_initialize(APA102_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize failed: %s", esp_err_to_name(err));
        free(s->frame);
        free(s);
        return err;
    }

    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = CONFIG_APA102_CLOCK_SPEED_HZ,
        .mode = 0,          /* CPOL=0 CPHA=0: APA102 samples on the rising edge */
        .spics_io_num = -1, /* no chip select */
        .queue_size = 1,
    };

    err = spi_bus_add_device(APA102_HOST, &dev_cfg, &s->spi);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device failed: %s", esp_err_to_name(err));
        spi_bus_free(APA102_HOST);
        free(s->frame);
        free(s);
        return err;
    }

    *out = s;
    ESP_LOGI(TAG, "APA102 strip ready: %u LEDs, CLK=GPIO%d, DATA=GPIO%d, %u Hz",
             s->num_leds, CONFIG_APA102_CLK_GPIO, CONFIG_APA102_DATA_GPIO,
             (unsigned)CONFIG_APA102_CLOCK_SPEED_HZ);
    return ESP_OK;
}

esp_err_t apa102_del(apa102_handle_t s)
{
    if (s == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    spi_bus_remove_device(s->spi);
    spi_bus_free(APA102_HOST);
    free(s->frame);
    free(s);
    return ESP_OK;
}

esp_err_t apa102_set_pixel(apa102_handle_t s, uint16_t index,
                           uint8_t r, uint8_t g, uint8_t b)
{
    if (s == NULL || index >= s->num_leds) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t *p = s->pixels + (size_t)index * 4;
    p[0] = (uint8_t)(0xE0 | (s->brightness & 0x1F)); /* 111 + global brightness */
    if (APA102_WIRE_IS_BGR) {
        p[1] = b;
        p[2] = g;
        p[3] = r;
    } else {
        p[1] = r;
        p[2] = g;
        p[3] = b;
    }
    return ESP_OK;
}

esp_err_t apa102_set_all(apa102_handle_t s, uint8_t r, uint8_t g, uint8_t b)
{
    if (s == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    for (uint16_t i = 0; i < s->num_leds; i++) {
        apa102_set_pixel(s, i, r, g, b);
    }
    return ESP_OK;
}

esp_err_t apa102_set_brightness(apa102_handle_t s, uint8_t brightness)
{
    if (s == NULL || brightness > 31) {
        return ESP_ERR_INVALID_ARG;
    }
    s->brightness = brightness;
    for (uint16_t i = 0; i < s->num_leds; i++) {
        s->pixels[(size_t)i * 4] = (uint8_t)(0xE0 | (brightness & 0x1F));
    }
    return ESP_OK;
}

esp_err_t apa102_clear(apa102_handle_t s)
{
    return apa102_set_all(s, 0, 0, 0);
}

esp_err_t apa102_refresh(apa102_handle_t s)
{
    if (s == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    spi_transaction_t t = {
        .length = s->frame_len * 8,
        .tx_buffer = s->frame,
        .rx_buffer = NULL,
    };

    esp_err_t err = spi_device_transmit(s->spi, &t);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_device_transmit failed: %s", esp_err_to_name(err));
    }
    return err;
}

uint16_t apa102_num_pixels(apa102_handle_t s)
{
    return s != NULL ? s->num_leds : 0;
}
