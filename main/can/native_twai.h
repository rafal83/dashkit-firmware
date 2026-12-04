#pragma once

#include "can_interface.h"
#include "driver/gpio.h"

typedef struct {
    int controller_id;
    uint8_t bus_id;
    gpio_num_t tx_gpio;
    gpio_num_t rx_gpio;
} native_twai_config_t;

typedef struct {
    uint32_t received;
    uint32_t transmitted;       // Frames submitted to the driver (zero in listen-only)
    uint32_t skipped;           // RTR or malformed classic frames
    uint32_t rx_missed;
    uint32_t rx_overrun;
    uint32_t bus_errors;
    uint32_t tx_failed;
    uint32_t rx_error_counter;
    uint32_t tx_error_counter;
    int state;
} native_twai_stats_t;

// One static instance per controller. Configure callbacks before start.
// Lifecycle calls (init/start/stop) are serialized by the CAN manager; stop
// joins the RX task before uninstalling. A stopped interface can be reinitialized.
can_interface_t *native_twai_create(const native_twai_config_t *config);
esp_err_t native_twai_get_stats(can_interface_t *iface, native_twai_stats_t *out);
