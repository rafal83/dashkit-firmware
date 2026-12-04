#include "can_manager.h"
#include "dashkit_config.h"
#include "freertos/queue.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct mock_queue {unsigned size, capacity, head, count; unsigned char data[];};
static QueueHandle_t queue;
QueueHandle_t xQueueCreate(unsigned count, unsigned size)
{
    queue = calloc(1, sizeof(*queue) + count * size); assert(queue);
    queue->capacity = count; queue->size = size; return queue;
}
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t timeout)
{
    (void)timeout; if (q->count == q->capacity) return pdFALSE;
    memcpy(q->data + ((q->head + q->count) % q->capacity) * q->size, item, q->size);
    q->count++; return pdTRUE;
}
BaseType_t xQueueReceive(QueueHandle_t q, void *out, TickType_t timeout)
{
    (void)timeout; if (!q->count) return pdFALSE;
    memcpy(out, q->data + q->head * q->size, q->size);
    q->head = (q->head + 1) % q->capacity; q->count--; return pdTRUE;
}
void vQueueDelete(QueueHandle_t q) { free(q); }
int64_t esp_timer_get_time(void) {return 123456;}
static unsigned dbc_calls, automation_calls, control_calls, send_calls;
static bool forward = true;
bool can_filter_is_used(uint8_t bus, uint32_t id) {(void)bus; (void)id; return true;}
bool can_filter_should_forward(uint8_t bus, uint32_t id) {(void)bus; (void)id; return forward;}
void dbc_observe_frame(const can_tagged_frame_t *frame) {(void)frame; dbc_calls++;}
void automation_manager_on_frame(const can_tagged_frame_t *frame)
{(void)frame; assert(dbc_calls > automation_calls); automation_calls++;}
void vehicle_control_on_frame(const can_tagged_frame_t *frame)
{(void)frame; assert(automation_calls > control_calls); control_calls++;}
static can_rx_callback_t receive;
static void set_cb(can_interface_t *self, can_rx_callback_t cb, void *arg)
{(void)self; (void)arg; receive = cb;}
static esp_err_t ok(can_interface_t *self) {(void)self; return ESP_OK;}
static esp_err_t send_spy(can_interface_t *self, const can_frame_t *frame)
{assert(self->bus_id == 1 && frame->id == 0x679); send_calls++; return ESP_OK;}

int main(void)
{
    assert(can_manager_init() == ESP_OK);
    assert(can_manager_init() == ESP_ERR_INVALID_STATE);
    assert(can_manager_add_interface(NULL) == ESP_ERR_INVALID_ARG);
    can_interface_t iface = {.init = ok, .start = ok, .stop = ok, .send = send_spy,
                            .set_rx_callback = set_cb, .bus_id = 1};
    assert(can_manager_add_interface(&iface) == ESP_OK);
    assert(can_manager_add_interface(&iface) == ESP_ERR_INVALID_ARG);
    assert(can_manager_start() == ESP_OK);
    can_tagged_frame_t tagged = {.bus_id = 1, .frame = {.id = 0x679, .dlc = 8, .data = {1,2,3,4,5,6,7,8}}};
    receive(&tagged, NULL);
    can_tagged_frame_t out;
    assert(can_manager_receive(&out, 0) == ESP_OK);
    assert(out.bus_id == 1 && out.timestamp_us == 123456 && out.frame.dlc == 8);
    assert(memcmp(out.frame.data, tagged.frame.data, 8) == 0);
    forward = false; receive(&tagged, NULL);
    assert(dbc_calls == 2 && control_calls == 2);
    assert(can_manager_receive(&out, 0) == ESP_ERR_TIMEOUT);
    forward = true;
    for (unsigned i = 0; i < queue->capacity + 1; i++) receive(&tagged, NULL);
    assert(can_manager_rx_dropped() == 1);
    assert(can_manager_send(1, &tagged.frame) == (DASHKIT_LISTEN_ONLY ? ESP_ERR_NOT_SUPPORTED : ESP_OK));
    assert(send_calls == (DASHKIT_LISTEN_ONLY ? 0 : 1));
    assert(can_manager_send(1, NULL) == ESP_ERR_INVALID_ARG);
    assert(can_manager_inject(NULL) == ESP_ERR_INVALID_ARG);
    tagged.frame.dlc = CAN_MAX_DATA_LEN + 1;
    assert(can_manager_inject(&tagged) == ESP_ERR_INVALID_ARG);
    assert(can_manager_stop() == ESP_OK); free(queue);
    printf("ALL CAN MANAGER TESTS PASSED (%s)\n", DASHKIT_LISTEN_ONLY ? "listen-only" : "normal");
}
