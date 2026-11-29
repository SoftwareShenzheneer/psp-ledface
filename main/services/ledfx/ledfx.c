#include <string.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "esp_log.h"
#include "nvs.h"

#include "ledfx.h"

static const char *TAG = "ledfx";

#define NVS_NAMESPACE  "ledfx"
#define NVS_KEY        "settings"
#define TASK_PERIOD_MS 20

#define BREATH_STEP    0.042f   /* sine advance per 20 ms tick -> ~3 s period */

static apa102_handle_t s_strip;
static SemaphoreHandle_t s_mutex;

static ledfx_settings_t s_settings = {
    .power = true,
    .r = 255, .g = 255, .b = 255,
    .brightness = 31,
    .effect = LEDFX_EFFECT_RAINBOW,
};

/* 0..255 position -> rainbow RGB (the classic "wheel"). */
static void wheel(uint8_t pos, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (pos < 85) {
        *r = (uint8_t)(255 - pos * 3);
        *g = (uint8_t)(pos * 3);
        *b = 0;
    } else if (pos < 170) {
        pos = (uint8_t)(pos - 85);
        *r = 0;
        *g = (uint8_t)(255 - pos * 3);
        *b = (uint8_t)(pos * 3);
    } else {
        pos = (uint8_t)(pos - 170);
        *r = (uint8_t)(pos * 3);
        *g = 0;
        *b = (uint8_t)(255 - pos * 3);
    }
}

static uint8_t scale8(uint8_t c, uint8_t v)
{
    return (uint8_t)(((uint16_t)c * v) / 255);
}

/* Persist current settings to NVS. Caller must hold s_mutex. */
static void settings_save(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, NVS_KEY, &s_settings, sizeof(s_settings));
        nvs_commit(h);
        nvs_close(h);
    }
}

static void settings_load(void)
{
    nvs_handle_t h;
    ledfx_settings_t loaded;

    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        size_t sz = sizeof(loaded);
        if (nvs_get_blob(h, NVS_KEY, &loaded, &sz) == ESP_OK && sz == sizeof(loaded)) {
            if (loaded.brightness > 31) {
                loaded.brightness = 31;
            }
            if (loaded.effect >= LEDFX_EFFECT_COUNT) {
                loaded.effect = LEDFX_EFFECT_SOLID;
            }
            s_settings = loaded;
        }
        nvs_close(h);
    }
}

/* Renders one frame. Only ever called from the render task. */
static void render(const ledfx_settings_t *s, uint32_t tick)
{
    const uint16_t n = apa102_num_pixels(s_strip);

    apa102_set_brightness(s_strip, s->brightness);

    if (!s->power || s->effect == LEDFX_EFFECT_OFF) {
        apa102_clear(s_strip);
        apa102_refresh(s_strip);
        return;
    }

    switch (s->effect) {
    case LEDFX_EFFECT_SOLID:
        apa102_set_all(s_strip, s->r, s->g, s->b);
        break;

    case LEDFX_EFFECT_RAINBOW:
        for (uint16_t i = 0; i < n; i++) {
            uint8_t r, g, b;
            uint8_t pos = (uint8_t)((uint32_t)i * 255 / n + tick * 3);
            wheel(pos, &r, &g, &b);
            apa102_set_pixel(s_strip, i, r, g, b);
        }
        break;

    case LEDFX_EFFECT_BREATHING: {
        float p = (float)tick * BREATH_STEP;
        uint8_t v = (uint8_t)((sinf(p) + 1.0f) * 127.5f);
        apa102_set_all(s_strip, scale8(s->r, v), scale8(s->g, v), scale8(s->b, v));
        break;
    }

    case LEDFX_EFFECT_PULSE:
        /* 500 ms on / 500 ms off at 20 ms ticks. */
        if ((tick % 50) < 25) {
            apa102_set_all(s_strip, s->r, s->g, s->b);
        } else {
            apa102_clear(s_strip);
        }
        break;

    default:
        apa102_clear(s_strip);
        break;
    }

    apa102_refresh(s_strip);
}

static void ledfx_task(void *arg)
{
    (void)arg;
    uint32_t tick = 0;

    while (true) {
        ledfx_settings_t s;
        ledfx_get_settings(&s);
        render(&s, tick);
        tick++;
        vTaskDelay(pdMS_TO_TICKS(TASK_PERIOD_MS));
    }
}

esp_err_t ledfx_init(apa102_handle_t strip)
{
    if (strip == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_strip = strip;
    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    settings_load();
    return ESP_OK;
}

esp_err_t ledfx_start(void)
{
    return xTaskCreate(ledfx_task, "ledfx", 4096, NULL, 5, NULL) == pdPASS
           ? ESP_OK : ESP_FAIL;
}

esp_err_t ledfx_get_settings(ledfx_settings_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }
    *out = s_settings;
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t ledfx_set_settings(const ledfx_settings_t *in)
{
    if (in == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }

    s_settings = *in;
    if (s_settings.brightness > 31) {
        s_settings.brightness = 31;
    }
    if (s_settings.effect >= LEDFX_EFFECT_COUNT) {
        s_settings.effect = LEDFX_EFFECT_SOLID;
    }

    settings_save();
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t ledfx_reset_settings(void)
{
    const ledfx_settings_t defaults = {
        .power = true,
        .r = 255, .g = 255, .b = 255,
        .brightness = 31,
        .effect = LEDFX_EFFECT_RAINBOW,
    };
    return ledfx_set_settings(&defaults);
}

esp_err_t ledfx_set_power(bool on)
{
    ledfx_settings_t s;
    esp_err_t err = ledfx_get_settings(&s);
    if (err != ESP_OK) {
        return err;
    }
    s.power = on;
    return ledfx_set_settings(&s);
}

esp_err_t ledfx_set_color(uint8_t r, uint8_t g, uint8_t b)
{
    ledfx_settings_t s;
    esp_err_t err = ledfx_get_settings(&s);
    if (err != ESP_OK) {
        return err;
    }
    s.r = r;
    s.g = g;
    s.b = b;
    return ledfx_set_settings(&s);
}

esp_err_t ledfx_set_brightness(uint8_t brightness)
{
    ledfx_settings_t s;
    esp_err_t err = ledfx_get_settings(&s);
    if (err != ESP_OK) {
        return err;
    }
    s.brightness = brightness;
    return ledfx_set_settings(&s);
}

esp_err_t ledfx_set_effect(uint8_t effect)
{
    ledfx_settings_t s;
    esp_err_t err = ledfx_get_settings(&s);
    if (err != ESP_OK) {
        return err;
    }
    s.effect = effect;
    return ledfx_set_settings(&s);
}
