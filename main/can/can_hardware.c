#include "can_hardware.h"
#include "board.h"
#include "can_manager.h"
#include "esp_log.h"
#include <inttypes.h>

#ifdef CONFIG_DASHKIT_BOARD_CAR_LIGHT_SYNC
#include "native_twai.h"
static can_interface_t *s_can[2];

esp_err_t can_hardware_register(void)
{
    const native_twai_config_t configs[] = {
        {.controller_id = CAN0_CONTROLLER_ID, .bus_id = CAN_BUS_CHASSIS,
         .tx_gpio = CAN0_PIN_TX, .rx_gpio = CAN0_PIN_RX},
        {.controller_id = CAN1_CONTROLLER_ID, .bus_id = CAN_BUS_VEHICLE,
         .tx_gpio = CAN1_PIN_TX, .rx_gpio = CAN1_PIN_RX},
    };
    for (int i = 0; i < 2; i++) {
        s_can[i] = native_twai_create(&configs[i]);
        if (!s_can[i]) return ESP_ERR_NO_MEM;
        esp_err_t err = can_manager_add_interface(s_can[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

void can_hardware_log_stats(void)
{
    for (int i = 0; i < 2; i++) {
        native_twai_stats_t st;
        if (native_twai_get_stats(s_can[i], &st) != ESP_OK) continue;
        ESP_LOGI("can_stats", "bus=%d rx=%" PRIu32 " tx=%" PRIu32 " skipped=%" PRIu32
                 " missed=%" PRIu32 " overrun=%" PRIu32 " errors=%" PRIu32
                 " tx_failed=%" PRIu32 " REC=%" PRIu32 " TEC=%" PRIu32 " state=%d",
                 i, st.received, st.transmitted, st.skipped, st.rx_missed,
                 st.rx_overrun, st.bus_errors, st.tx_failed, st.rx_error_counter,
                 st.tx_error_counter, st.state);
    }
}
#else
#include "mcp251xfd.h"

esp_err_t can_hardware_register(void)
{
    const mcp251xfd_config_t configs[] = {
        {.spi_host = CAN0_SPI_HOST, .pin_mosi = CAN0_PIN_MOSI,
         .pin_sclk = CAN0_PIN_SCLK, .pin_miso = CAN0_PIN_MISO,
         .pin_cs = CAN0_PIN_CS, .pin_int = CAN0_PIN_INT,
         .spi_clock_hz = CAN0_SPI_CLOCK_HZ, .osc_freq_hz = CAN0_OSC_FREQ_HZ,
         .bitrate = CAN_NOMINAL_BITRATE, .bitrate_data = 0, .bus_id = CAN_BUS_CHASSIS},
        {.spi_host = CAN1_SPI_HOST, .pin_mosi = CAN1_PIN_MOSI,
         .pin_sclk = CAN1_PIN_SCLK, .pin_miso = CAN1_PIN_MISO,
         .pin_cs = CAN1_PIN_CS, .pin_int = CAN1_PIN_INT,
         .spi_clock_hz = CAN1_SPI_CLOCK_HZ, .osc_freq_hz = CAN1_OSC_FREQ_HZ,
         .bitrate = CAN_NOMINAL_BITRATE, .bitrate_data = 0, .bus_id = CAN_BUS_VEHICLE},
    };
    for (int i = 0; i < 2; i++) {
        can_interface_t *iface = mcp251xfd_create(&configs[i]);
        if (!iface) return ESP_ERR_NO_MEM;
        esp_err_t err = can_manager_add_interface(iface);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

void can_hardware_log_stats(void) {}
#endif
