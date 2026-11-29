#include <string.h>

#include "esp_log.h"

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "gatt.h"
#include "ledfx.h"

static const char *TAG = "gatt";

#define DEVICE_NAME "psp-ledface"

/* 128-bit custom service UUID. */
static const ble_uuid128_t svc_uuid = BLE_UUID128_INIT(
    0x9a, 0x7c, 0x2e, 0x10, 0x4b, 0x1f, 0x4c, 0x6a,
    0x9f, 0x2e, 0x3d, 0x7b, 0x8a, 0x0e, 0x2c, 0x00);

/* 16-bit characteristic UUIDs inside the custom service. */
static const ble_uuid16_t chr_power_uuid      = BLE_UUID16_INIT(0xA001);
static const ble_uuid16_t chr_color_uuid      = BLE_UUID16_INIT(0xA002);
static const ble_uuid16_t chr_brightness_uuid = BLE_UUID16_INIT(0xA003);
static const ble_uuid16_t chr_effect_uuid     = BLE_UUID16_INIT(0xA004);

static uint16_t chr_power_handle;
static uint16_t chr_color_handle;
static uint16_t chr_brightness_handle;
static uint16_t chr_effect_handle;

static uint8_t s_own_addr_type;

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg);
static void gatt_advertise(void);

static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &chr_power_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &chr_power_handle,
            },
            {
                .uuid = &chr_color_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &chr_color_handle,
            },
            {
                .uuid = &chr_brightness_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &chr_brightness_handle,
            },
            {
                .uuid = &chr_effect_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &chr_effect_handle,
            },
            { 0, /* no more characteristics */ },
        },
    },
    { 0, /* no more services */ },
};

/* Append a value to a read response. */
static int chr_read_append(struct os_mbuf *om, const void *val, uint16_t len)
{
    int rc = os_mbuf_append(om, val, len);
    return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

/* Copy an incoming write payload into dst, enforcing its length. */
static int chr_write_copy(struct os_mbuf *om, uint16_t min_len, uint16_t max_len,
                          void *dst, uint16_t *len)
{
    uint16_t om_len = OS_MBUF_PKTLEN(om);
    if (om_len < min_len || om_len > max_len) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    int rc = ble_hs_mbuf_to_flat(om, dst, max_len, len);
    return rc == 0 ? 0 : BLE_ATT_ERR_UNLIKELY;
}

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        ledfx_settings_t s;
        if (ledfx_get_settings(&s) != ESP_OK) {
            return BLE_ATT_ERR_UNLIKELY;
        }

        if (attr_handle == chr_power_handle) {
            uint8_t v = s.power ? 1 : 0;
            return chr_read_append(ctxt->om, &v, 1);
        }
        if (attr_handle == chr_color_handle) {
            uint8_t c[3] = { s.r, s.g, s.b };
            return chr_read_append(ctxt->om, c, 3);
        }
        if (attr_handle == chr_brightness_handle) {
            return chr_read_append(ctxt->om, &s.brightness, 1);
        }
        if (attr_handle == chr_effect_handle) {
            return chr_read_append(ctxt->om, &s.effect, 1);
        }
        return BLE_ATT_ERR_UNLIKELY;
    }

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        int rc = 0;

        if (attr_handle == chr_power_handle) {
            uint8_t v;
            rc = chr_write_copy(ctxt->om, 1, 1, &v, NULL);
            if (rc == 0) {
                ledfx_set_power(v != 0);
            }
        } else if (attr_handle == chr_color_handle) {
            uint8_t c[3];
            rc = chr_write_copy(ctxt->om, 3, 3, c, NULL);
            if (rc == 0) {
                ledfx_set_color(c[0], c[1], c[2]);
            }
        } else if (attr_handle == chr_brightness_handle) {
            uint8_t v;
            rc = chr_write_copy(ctxt->om, 1, 1, &v, NULL);
            if (rc == 0) {
                ledfx_set_brightness(v);
            }
        } else if (attr_handle == chr_effect_handle) {
            uint8_t v;
            rc = chr_write_copy(ctxt->om, 1, 1, &v, NULL);
            if (rc == 0) {
                ledfx_set_effect(v);
            }
        } else {
            return BLE_ATT_ERR_UNLIKELY;
        }

        if (rc == 0) {
            ble_gatts_chr_updated(attr_handle); /* notify subscribed peers */
        }
        return rc;
    }

    return BLE_ATT_ERR_UNLIKELY;
}

static int gatt_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        ESP_LOGI(TAG, "connect status=%d", event->connect.status);
        if (event->connect.status != 0) {
            gatt_advertise();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnect reason=%d", event->disconnect.reason);
        gatt_advertise();
        return 0;

    default:
        return 0;
    }
}

static void gatt_advertise(void)
{
    struct ble_gap_adv_params adv_params;
    struct ble_hs_adv_fields fields;
    const char *name;
    int rc;

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    name = ble_svc_gap_device_name();
    fields.name = (uint8_t *)name;
    fields.name_len = strlen(name);
    fields.name_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields: %d", rc);
        return;
    }

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &adv_params, gatt_gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_start: %d", rc);
    }
}

static void gatt_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_util_ensure_addr: %d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_id_infer_auto: %d", rc);
        return;
    }
    gatt_advertise();
}

static void gatt_on_reset(int reason)
{
    ESP_LOGE(TAG, "NimBLE reset; reason=%d", reason);
}

static void gatt_register_cb(struct ble_gatt_register_ctxt *ctxt, void *arg)
{
    (void)arg;
    switch (ctxt->op) {
    case BLE_GATT_REGISTER_OP_SVC:
        ESP_LOGI(TAG, "registered service handle=%d", ctxt->svc.handle);
        break;
    case BLE_GATT_REGISTER_OP_CHR:
        ESP_LOGI(TAG, "registered characteristic val_handle=%d", ctxt->chr.val_handle);
        break;
    case BLE_GATT_REGISTER_OP_DSC:
        break;
    default:
        break;
    }
}

static void gatt_host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "BLE host task started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t gatt_init(void)
{
    int rc = nimble_port_init();
    if (rc != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init: %d", rc);
        return rc;
    }

    ble_hs_cfg.reset_cb = gatt_on_reset;
    ble_hs_cfg.sync_cb = gatt_on_sync;
    ble_hs_cfg.gatts_register_cb = gatt_register_cb;

    ble_svc_gap_init();
    ble_svc_gatt_init();

    rc = ble_gatts_count_cfg(gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_count_cfg: %d", rc);
        return rc;
    }
    rc = ble_gatts_add_svcs(gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_add_svcs: %d", rc);
        return rc;
    }

    rc = ble_svc_gap_device_name_set(DEVICE_NAME);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_svc_gap_device_name_set: %d", rc);
        return rc;
    }

    return ESP_OK;
}

void gatt_start(void)
{
    nimble_port_freertos_init(gatt_host_task);
}
