/*
 * psp-ledface — BLE-controlled addressable-LED mod for the PSP.
 *
 * Boots the HD107S (APA102/SK9822-family) strip, loads persisted settings from
 * NVS, starts the effects task, and brings up a NimBLE GATT server so a
 * companion app can set power/color/brightness/effect.
 */
#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_err.h"
#include "nvs_flash.h"
#include "driver/gpio.h"

#include "apa102.h"
#include "ledfx.h"
#include "gatt.h"

static const char *TAG = "main";

/* XIAO ESP32S3 onboard yellow user LED: GPIO21, active-low. */
#define USER_LED_GPIO 21

/* Blinks the onboard LED so the board is visibly alive even before the strip
 * is wired up. */
static void heartbeat_task(void *arg)
{
    (void)arg;

    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << USER_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    gpio_set_level(USER_LED_GPIO, 1); /* off */

    while (true) {
        gpio_set_level(USER_LED_GPIO, 0); /* on */
        vTaskDelay(pdMS_TO_TICKS(250));
        gpio_set_level(USER_LED_GPIO, 1); /* off */
        vTaskDelay(pdMS_TO_TICKS(750));
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    apa102_handle_t strip = NULL;
    ESP_ERROR_CHECK(apa102_new(&strip));

    ESP_ERROR_CHECK(ledfx_init(strip));
    ESP_ERROR_CHECK(ledfx_start());

    ESP_ERROR_CHECK(gatt_init());
    gatt_start();

    xTaskCreate(heartbeat_task, "heartbeat", 2048, NULL, 1, NULL);

    ESP_LOGI(TAG, "psp-ledface ready (%u LEDs)", apa102_num_pixels(strip));
}
