#include <string.h>
#include <stdbool.h>
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "ble.h"
#include "led.h"
#include "cli.h"

static const char *TAG = "ble";

#define DEVICE_NAME  "ZeroSensorBLE"

// 커스텀 GATT 서비스 / 특성 UUID (16-bit, 0xFFF0 범위)
// Service:       0xFFF0
// CMD Write:     0xFFF1  (client → device)
// CMD Notify:    0xFFF2  (device → client, notify + read)

static uint8_t  s_own_addr_type;
static bool     s_connected     = false;
static uint16_t s_conn_handle   = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_resp_val_handle;  // CMD Notify 특성의 value handle
static QueueHandle_t s_cmd_queue;
static QueueHandle_t s_resp_queue;
static struct ble_npl_event s_resp_event;

#define BLE_CMD_QUEUE_LEN  8
#define BLE_RESP_QUEUE_LEN 8
#define BLE_CMD_TASK_STACK 6144

typedef struct {
    uint16_t conn_handle;
    char line[CLI_MAX_LINE];
} ble_cmd_req_t;

typedef struct {
    uint16_t conn_handle;
    bool reboot_after_send;
    char resp[CLI_MAX_RESP];
} ble_resp_t;

bool ble_is_connected(void)
{
    return s_connected;
}

// ----------------------------------------------------------------
// GATT 접근 콜백
// ----------------------------------------------------------------

static void ble_send_response(uint16_t conn_handle, const char *resp)
{
    struct os_mbuf *om;
    int rc;

    if (!resp) return;

    om = ble_hs_mbuf_from_flat(resp, strlen(resp));
    if (!om) {
        ESP_LOGE(TAG, "notify alloc failed");
        return;
    }

    rc = ble_gatts_notify_custom(conn_handle, s_resp_val_handle, om);

    if (rc != 0) {
        ESP_LOGW(TAG, "notify rc=%d", rc);
    }
}

static void ble_reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();
}

static void ble_resp_event_cb(struct ble_npl_event *ev)
{
    ble_resp_t item;

    while (s_resp_queue && xQueueReceive(s_resp_queue, &item, 0) == pdTRUE) {
        ble_send_response(item.conn_handle, item.resp);

        if (item.reboot_after_send) {
            xTaskCreate(ble_reboot_task, "ble_reboot_task", 2048, NULL, 5, NULL);
        }
    }
}

static void ble_queue_response(uint16_t conn_handle, const char *resp,
                               bool reboot_after_send)
{
    ble_resp_t item = {
        .conn_handle = conn_handle,
        .reboot_after_send = reboot_after_send,
    };
    UBaseType_t queued_before = 0;

    if (resp) {
        snprintf(item.resp, sizeof(item.resp), "%s", resp);
    } else {
        item.resp[0] = '\0';
    }

    if (!s_resp_queue) {
        ESP_LOGW(TAG, "resp queue not ready");
        return;
    }

    queued_before = uxQueueMessagesWaiting(s_resp_queue);
    if (xQueueSend(s_resp_queue, &item, 0) != pdTRUE) {
        ESP_LOGW(TAG, "resp queue full, drop");
        return;
    }

    if (queued_before == 0) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_resp_event);
    }
}

static void ble_cmd_task(void *arg)
{
    ble_cmd_req_t req;

    while (1) {
        if (xQueueReceive(s_cmd_queue, &req, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        cli_tokens_t tokens;
        cli_tokenize(req.line, &tokens);

        char resp[CLI_MAX_RESP];
        cli_dispatch(&tokens, resp, sizeof(resp));
        ble_queue_response(req.conn_handle, resp,
                           tokens.count > 0 && strcmp(tokens.tokens[0], "reboot") == 0);
    }
}

static int cmd_write_cb(uint16_t conn_handle, uint16_t attr_handle,
                        struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    uint16_t data_len = OS_MBUF_PKTLEN(ctxt->om);
    if (data_len == 0) return 0;
    if (data_len >= CLI_MAX_LINE) data_len = CLI_MAX_LINE - 1;

    char line[CLI_MAX_LINE];
    os_mbuf_copydata(ctxt->om, 0, data_len, line);
    line[data_len] = '\0';

    // 줄끝 문자 제거
    while (data_len > 0 && (line[data_len - 1] == '\r' || line[data_len - 1] == '\n')) {
        line[--data_len] = '\0';
    }

    ble_cmd_req_t req = {
        .conn_handle = conn_handle,
    };
    memcpy(req.line, line, data_len + 1);

    if (!s_cmd_queue || xQueueSend(s_cmd_queue, &req, 0) != pdTRUE) {
        ESP_LOGW(TAG, "cmd queue full, drop: %s", line);
    }

    return 0;
}

static int resp_read_cb(uint16_t conn_handle, uint16_t attr_handle,
                        struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    // 응답은 notify 경로를 통해서만 전달한다
    os_mbuf_append(ctxt->om, "", 0);
    return 0;
}

// ----------------------------------------------------------------
// GATT 서비스 테이블
// ----------------------------------------------------------------

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0xFFF0),
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                // CMD Write: client가 명령 문자열을 write
                .uuid       = BLE_UUID16_DECLARE(0xFFF1),
                .access_cb  = cmd_write_cb,
                .flags      = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                // CMD Notify: device가 응답을 notify
                .uuid       = BLE_UUID16_DECLARE(0xFFF2),
                .access_cb  = resp_read_cb,
                .flags      = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_resp_val_handle,
            },
            { 0 }
        },
    },
    { 0 }
};

// ----------------------------------------------------------------
// GAP 이벤트 핸들러
// ----------------------------------------------------------------
static void ble_advertise(void);

static int ble_gap_event_cb(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_connected   = true;
            s_conn_handle = event->connect.conn_handle;
            led_set_state(LED_STATE_CONNECTED);
            ESP_LOGI(TAG, "BLE connected  handle=%d", s_conn_handle);
        } else {
            ESP_LOGW(TAG, "BLE connect failed, status=%d", event->connect.status);
            ble_advertise();
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        s_connected   = false;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        led_set_state(LED_STATE_IDLE);
        ESP_LOGI(TAG, "BLE disconnected  reason=%d", event->disconnect.reason);
        ble_advertise();
        break;

    default:
        break;
    }
    return 0;
}

// ----------------------------------------------------------------
// 광고 시작
// ----------------------------------------------------------------
static void ble_advertise(void)
{
    struct ble_gap_adv_params adv_params = {0};
    struct ble_hs_adv_fields  fields     = {0};
    int rc;

    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;

    const char *name = ble_svc_gap_device_name();
    fields.name             = (uint8_t *)name;
    fields.name_len         = strlen(name);
    fields.name_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields rc=%d", rc);
        return;
    }

    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &adv_params, ble_gap_event_cb, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_start rc=%d", rc);
        return;
    }

    ESP_LOGI(TAG, "Advertising as \"%s\"", name);
}

// ----------------------------------------------------------------
// NimBLE 호스트 동기화 콜백
// ----------------------------------------------------------------
static void ble_on_sync(void)
{
    int rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_id_infer_auto rc=%d", rc);
        return;
    }
    ble_advertise();
}

// ----------------------------------------------------------------
// NimBLE 호스트 태스크
// ----------------------------------------------------------------
static void ble_host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

// ----------------------------------------------------------------
// 공개 초기화 함수
// ----------------------------------------------------------------
void ble_init(void)
{
    ESP_ERROR_CHECK(nimble_port_init());

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(DEVICE_NAME);

    // 커스텀 GATT 서비스 등록
    int rc = ble_gatts_count_cfg(s_gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_count_cfg rc=%d", rc);
    }
    rc = ble_gatts_add_svcs(s_gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_add_svcs rc=%d", rc);
    }

    ble_hs_cfg.sync_cb = ble_on_sync;

    s_cmd_queue = xQueueCreate(BLE_CMD_QUEUE_LEN, sizeof(ble_cmd_req_t));
    s_resp_queue = xQueueCreate(BLE_RESP_QUEUE_LEN, sizeof(ble_resp_t));
    ESP_ERROR_CHECK((s_cmd_queue && s_resp_queue) ? ESP_OK : ESP_ERR_NO_MEM);
    ble_npl_event_init(&s_resp_event, ble_resp_event_cb, NULL);
    xTaskCreate(ble_cmd_task, "ble_cmd_task", BLE_CMD_TASK_STACK, NULL, 5, NULL);

    nimble_port_freertos_init(ble_host_task);
    ESP_LOGI(TAG, "BLE init done");
}

