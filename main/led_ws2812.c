// Integrated GPIO8 status LED only. No external lighting or animation service.
#include "led.h"
#include "board.h"
#include "driver/rmt_tx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static rmt_channel_handle_t s_channel;
static rmt_encoder_handle_t s_encoder;
static SemaphoreHandle_t s_lock;
static rmt_symbol_word_t s_symbols[25];

esp_err_t led_init(void)
{
    const int pin = CONFIG_DASHKIT_STATUS_LED_GPIO;
    if (pin < 0) return ESP_OK;
    if (!GPIO_IS_VALID_OUTPUT_GPIO(pin) || pin == CAN0_PIN_TX || pin == CAN0_PIN_RX ||
        pin == CAN1_PIN_TX || pin == CAN1_PIN_RX) return ESP_ERR_INVALID_ARG;
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;
    const rmt_tx_channel_config_t config = {
        .gpio_num = pin, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = 10000000,
        .mem_block_symbols = 48, .trans_queue_depth = 1,
    };
    esp_err_t err = rmt_new_tx_channel(&config, &s_channel);
    if (err != ESP_OK) goto fail;
    const rmt_copy_encoder_config_t encoder = {};
    err = rmt_new_copy_encoder(&encoder, &s_encoder);
    if (err != ESP_OK) goto fail;
    err = rmt_enable(s_channel);
    if (err != ESP_OK) goto fail;
    led_set_color(LED_COLOR_OFF);
    return ESP_OK;
fail:
    if (s_encoder) rmt_del_encoder(s_encoder);
    if (s_channel) rmt_del_channel(s_channel);
    vSemaphoreDelete(s_lock);
    s_encoder = NULL;
    s_channel = NULL;
    s_lock = NULL;
    return err;
}

void led_set_rgb(bool r, bool g, bool b)
{
    if (!s_channel || !s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    // GRB, 10% brightness; integer timing, no floating point or background task.
    const uint8_t bytes[] = {g ? 25 : 0, r ? 25 : 0, b ? 25 : 0};
    for (int bit = 0; bit < 24; bit++) {
        bool one = (bytes[bit / 8] >> (7 - bit % 8)) & 1;
        s_symbols[bit] = (rmt_symbol_word_t){
            .level0 = 1, .duration0 = one ? 9 : 3,
            .level1 = 0, .duration1 = one ? 3 : 9,
        };
    }
    s_symbols[24] = (rmt_symbol_word_t){.level0 = 0, .duration0 = 500,
                                      .level1 = 0, .duration1 = 500};
    const rmt_transmit_config_t tx = {.loop_count = 0};
    if (rmt_transmit(s_channel, s_encoder, s_symbols, sizeof(s_symbols), &tx) == ESP_OK) {
        // Keep the buffer alive and immutable until the asynchronous TX ends.
        rmt_tx_wait_all_done(s_channel, -1);
    }
    xSemaphoreGive(s_lock);
}

void led_set_color(led_color_t color)
{
    switch (color) {
        case LED_COLOR_OFF:     led_set_rgb(0, 0, 0); break;
        case LED_COLOR_RED:     led_set_rgb(1, 0, 0); break;
        case LED_COLOR_GREEN:   led_set_rgb(0, 1, 0); break;
        case LED_COLOR_BLUE:    led_set_rgb(0, 0, 1); break;
        case LED_COLOR_YELLOW:  led_set_rgb(1, 1, 0); break;
        case LED_COLOR_CYAN:    led_set_rgb(0, 1, 1); break;
        case LED_COLOR_MAGENTA: led_set_rgb(1, 0, 1); break;
        case LED_COLOR_WHITE:   led_set_rgb(1, 1, 1); break;
    }
}
