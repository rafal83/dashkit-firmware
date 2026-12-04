#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
typedef struct mock_twai *twai_handle_t;
typedef enum {TWAI_MODE_NORMAL, TWAI_MODE_NO_ACK, TWAI_MODE_LISTEN_ONLY} twai_mode_t;
typedef enum {TWAI_STATE_STOPPED, TWAI_STATE_RUNNING, TWAI_STATE_BUS_OFF, TWAI_STATE_RECOVERING} twai_state_t;
typedef struct {
    int controller_id, tx_io, rx_io;
    twai_mode_t mode;
    uint32_t rx_queue_len, tx_queue_len, alerts_enabled;
} twai_general_config_t;
#define TWAI_GENERAL_CONFIG_DEFAULT(tx, rx, m) {.tx_io = (tx), .rx_io = (rx), .mode = (m)}
typedef struct {int bitrate;} twai_timing_config_t;
#define TWAI_TIMING_CONFIG_500KBITS() {.bitrate = 500000}
typedef struct {bool accept_all;} twai_filter_config_t;
#define TWAI_FILTER_CONFIG_ACCEPT_ALL() {.accept_all = true}
#define TWAI_ALERT_BUS_OFF 1
#define TWAI_ALERT_BUS_RECOVERED 2
typedef struct {
    uint32_t identifier;
    uint8_t data_length_code, data[8];
    bool extd, rtr, dlc_non_comp;
} twai_message_t;
typedef struct {
    twai_state_t state;
    uint32_t rx_missed_count, rx_overrun_count, bus_error_count, tx_failed_count;
    uint32_t rx_error_counter, tx_error_counter;
} twai_status_info_t;
esp_err_t twai_driver_install_v2(const twai_general_config_t *, const twai_timing_config_t *, const twai_filter_config_t *, twai_handle_t *);
esp_err_t twai_start_v2(twai_handle_t);
esp_err_t twai_stop_v2(twai_handle_t);
esp_err_t twai_driver_uninstall_v2(twai_handle_t);
esp_err_t twai_receive_v2(twai_handle_t, twai_message_t *, TickType_t);
esp_err_t twai_transmit_v2(twai_handle_t, const twai_message_t *, TickType_t);
esp_err_t twai_get_status_info_v2(twai_handle_t, twai_status_info_t *);
esp_err_t twai_read_alerts_v2(twai_handle_t, uint32_t *, TickType_t);
esp_err_t twai_initiate_recovery_v2(twai_handle_t);
