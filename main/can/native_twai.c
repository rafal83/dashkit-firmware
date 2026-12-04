// Native dual-controller backend. Uses the handle-based TWAI v2 API and the
// CHASSIS=0 / BODY=1 wiring established by Car-Light-Sync, without its services.
#include "native_twai.h"
#include "dashkit_config.h"
#include "driver/twai.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "soc/soc_caps.h"
#include <stdatomic.h>
#include <string.h>

#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(5, 2, 0) || SOC_TWAI_CONTROLLER_NUM < 2
#error "DashKit dual TWAI requires ESP-IDF >= 5.2 and two native controllers"
#endif

static const char *TAG = "native_twai";

typedef struct {
    can_interface_t iface;
    native_twai_config_t config;
    bool claimed;
    twai_handle_t handle;
    TaskHandle_t rx_task;
    SemaphoreHandle_t lock;
    SemaphoreHandle_t rx_done;
    atomic_bool running;
    can_rx_callback_t callback;
    void *user_ctx;
    atomic_uint received;
    atomic_uint transmitted;
    atomic_uint skipped;
} native_twai_context_t;

static native_twai_context_t s_buses[2];

static void service_alerts(native_twai_context_t *ctx)
{
    uint32_t alerts = 0;
    if (twai_read_alerts_v2(ctx->handle, &alerts, 0) != ESP_OK) return;
    // No recovery path ever switches a listen-only build into normal mode.
    if (!DASHKIT_LISTEN_ONLY && (alerts & TWAI_ALERT_BUS_OFF)) {
        ESP_LOGW(TAG, "bus=%u bus-off; initiating recovery", ctx->iface.bus_id);
        twai_initiate_recovery_v2(ctx->handle);
    }
    if (!DASHKIT_LISTEN_ONLY && (alerts & TWAI_ALERT_BUS_RECOVERED)) {
        esp_err_t err = twai_start_v2(ctx->handle);
        if (err != ESP_OK) ESP_LOGE(TAG, "recovery restart: %s", esp_err_to_name(err));
    }
}

static void rx_task(void *arg)
{
    native_twai_context_t *ctx = arg;
    TickType_t last_check = xTaskGetTickCount();
    while (atomic_load(&ctx->running)) {
        twai_message_t msg;
        esp_err_t err = twai_receive_v2(ctx->handle, &msg, pdMS_TO_TICKS(100));
        if (!atomic_load(&ctx->running)) break;
        if (err == ESP_OK) {
            // DashKit and DashPilot carry data frames, without an RTR flag.
            // Do not turn RTRs or noncompliant DLCs into fabricated telemetry.
            if (msg.rtr || msg.dlc_non_comp || msg.data_length_code > 8) {
                atomic_fetch_add(&ctx->skipped, 1);
            } else {
                int64_t now_us = esp_timer_get_time();
                can_tagged_frame_t tagged = {
                    .frame = {.id = msg.identifier, .dlc = msg.data_length_code,
                              .extended = msg.extd, .fd = false, .brs = false},
                    .bus_id = ctx->iface.bus_id,
                    .timestamp_us = (uint32_t)now_us,
                    .capture_timestamp_us = (uint64_t)now_us,
                };
                memcpy(tagged.frame.data, msg.data, msg.data_length_code);
                atomic_fetch_add(&ctx->received, 1);
                if (ctx->callback) ctx->callback(&tagged, ctx->user_ctx);
            }
        } else if (err != ESP_ERR_TIMEOUT) {
            // A recovering/stopped controller must not spin at priority 10.
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        TickType_t now = xTaskGetTickCount();
        if (now - last_check >= pdMS_TO_TICKS(100)) {
            service_alerts(ctx);
            last_check = now;
        }
    }
    xSemaphoreGive(ctx->rx_done);
    vTaskDelete(NULL);
}

static esp_err_t native_init(can_interface_t *self)
{
    native_twai_context_t *ctx = self->ctx;
    xSemaphoreTake(ctx->lock, portMAX_DELAY);
    if (ctx->handle) {
        xSemaphoreGive(ctx->lock);
        return ESP_ERR_INVALID_STATE;
    }
    twai_general_config_t general = TWAI_GENERAL_CONFIG_DEFAULT(
        ctx->config.tx_gpio, ctx->config.rx_gpio,
        DASHKIT_LISTEN_ONLY ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
    general.controller_id = ctx->config.controller_id;
    general.rx_queue_len = 128;
    general.tx_queue_len = DASHKIT_LISTEN_ONLY ? 0 : 16;
    general.alerts_enabled = TWAI_ALERT_BUS_OFF | TWAI_ALERT_BUS_RECOVERED;
    const twai_timing_config_t timing = TWAI_TIMING_CONFIG_500KBITS();
    const twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    esp_err_t err = twai_driver_install_v2(&general, &timing, &filter, &ctx->handle);
    if (err == ESP_OK) {
        atomic_store(&ctx->received, 0);
        atomic_store(&ctx->transmitted, 0);
        atomic_store(&ctx->skipped, 0);
        ESP_LOGI(TAG, "bus=%u controller=%d TX=%d RX=%d 500k %s (classic CAN only)",
                 self->bus_id, general.controller_id, ctx->config.tx_gpio,
                 ctx->config.rx_gpio, DASHKIT_LISTEN_ONLY ? "LISTEN_ONLY" : "NORMAL");
    }
    xSemaphoreGive(ctx->lock);
    return err;
}

static esp_err_t native_start(can_interface_t *self)
{
    native_twai_context_t *ctx = self->ctx;
    xSemaphoreTake(ctx->lock, portMAX_DELAY);
    if (!ctx->handle || atomic_load(&ctx->running)) {
        xSemaphoreGive(ctx->lock);
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = twai_start_v2(ctx->handle);
    if (err == ESP_OK) {
        atomic_store(&ctx->running, true);
        if (xTaskCreate(rx_task, "twai_rx", 4096, ctx, 10, &ctx->rx_task) != pdPASS) {
            atomic_store(&ctx->running, false);
            twai_stop_v2(ctx->handle);
            ctx->rx_task = NULL;
            err = ESP_ERR_NO_MEM;
        }
    }
    xSemaphoreGive(ctx->lock);
    return err;
}

static esp_err_t native_stop(can_interface_t *self)
{
    native_twai_context_t *ctx = self->ctx;
    // Release the lock while joining: an RX callback may be finishing send().
    xSemaphoreTake(ctx->lock, portMAX_DELAY);
    atomic_store(&ctx->running, false);
    xSemaphoreGive(ctx->lock);
    if (ctx->rx_task) {
        xSemaphoreTake(ctx->rx_done, portMAX_DELAY);
        ctx->rx_task = NULL;
    }
    xSemaphoreTake(ctx->lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    if (ctx->handle) {
        twai_status_info_t status;
        err = twai_get_status_info_v2(ctx->handle, &status);
        if (err == ESP_OK && status.state == TWAI_STATE_RUNNING) {
            err = twai_stop_v2(ctx->handle);
        }
        if (err == ESP_OK) err = twai_driver_uninstall_v2(ctx->handle);
        if (err == ESP_OK) ctx->handle = NULL;
    }
    xSemaphoreGive(ctx->lock);
    return err;
}

static esp_err_t native_send(can_interface_t *self, const can_frame_t *frame)
{
    if (!frame) return ESP_ERR_INVALID_ARG;
    // Reject FD/BRS explicitly, including FD frames with <=8 bytes.
    if (frame->fd || frame->brs || frame->dlc > 8) return ESP_ERR_NOT_SUPPORTED;
    if (frame->id > (frame->extended ? 0x1fffffffU : 0x7ffU)) return ESP_ERR_INVALID_ARG;
    if (DASHKIT_LISTEN_ONLY) return ESP_ERR_NOT_SUPPORTED;
    native_twai_context_t *ctx = self->ctx;
    xSemaphoreTake(ctx->lock, portMAX_DELAY);
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (ctx->handle && atomic_load(&ctx->running)) {
        twai_message_t msg = {.identifier = frame->id, .extd = frame->extended,
                              .data_length_code = frame->dlc};
        memcpy(msg.data, frame->data, frame->dlc);
        err = twai_transmit_v2(ctx->handle, &msg, pdMS_TO_TICKS(10));
        if (err == ESP_OK) atomic_fetch_add(&ctx->transmitted, 1);
    }
    xSemaphoreGive(ctx->lock);
    return err;
}

static void set_rx_callback(can_interface_t *self, can_rx_callback_t cb, void *arg)
{
    native_twai_context_t *ctx = self->ctx;
    ctx->callback = cb;
    ctx->user_ctx = arg;
}

can_interface_t *native_twai_create(const native_twai_config_t *config)
{
    if (!config || config->controller_id < 0 || config->controller_id >= 2 ||
        config->bus_id > 1 || config->tx_gpio == config->rx_gpio ||
        !GPIO_IS_VALID_OUTPUT_GPIO(config->tx_gpio) || !GPIO_IS_VALID_GPIO(config->rx_gpio)) return NULL;
    native_twai_context_t *ctx = &s_buses[config->controller_id];
    if (ctx->claimed) return NULL;
    ctx->lock = xSemaphoreCreateMutex();
    ctx->rx_done = xSemaphoreCreateBinary();
    if (!ctx->lock || !ctx->rx_done) {
        if (ctx->lock) vSemaphoreDelete(ctx->lock);
        if (ctx->rx_done) vSemaphoreDelete(ctx->rx_done);
        return NULL;
    }
    ctx->config = *config;
    ctx->iface = (can_interface_t){.init = native_init, .start = native_start,
        .stop = native_stop, .send = native_send, .set_rx_callback = set_rx_callback,
        .bus_id = config->bus_id, .ctx = ctx};
    ctx->claimed = true;
    return &ctx->iface;
}

esp_err_t native_twai_get_stats(can_interface_t *iface, native_twai_stats_t *out)
{
    if (!iface || !out) return ESP_ERR_INVALID_ARG;
    native_twai_context_t *ctx = iface->ctx;
    xSemaphoreTake(ctx->lock, portMAX_DELAY);
    twai_status_info_t status;
    esp_err_t err = ctx->handle ? twai_get_status_info_v2(ctx->handle, &status) : ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        *out = (native_twai_stats_t){
            .received = atomic_load(&ctx->received), .transmitted = atomic_load(&ctx->transmitted),
            .skipped = atomic_load(&ctx->skipped), .rx_missed = status.rx_missed_count,
            .rx_overrun = status.rx_overrun_count, .bus_errors = status.bus_error_count,
            .tx_failed = status.tx_failed_count, .rx_error_counter = status.rx_error_counter,
            .tx_error_counter = status.tx_error_counter, .state = status.state,
        };
    }
    xSemaphoreGive(ctx->lock);
    return err;
}
