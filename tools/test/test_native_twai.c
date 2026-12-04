// Execute the actual backend with two independent model controllers and real
// pthread RX workers. No ESP hardware, no vehicle writes. Both build modes run.
#include "native_twai.h"
#include "dashkit_config.h"
#include "driver/twai.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

struct mock_semaphore {pthread_mutex_t lock; pthread_cond_t cv; unsigned count;};
static struct mock_semaphore *semaphores[8];
static unsigned semaphore_count;
SemaphoreHandle_t xSemaphoreCreateBinary(void)
{
    SemaphoreHandle_t s = calloc(1, sizeof(*s)); assert(s);
    pthread_mutex_init(&s->lock, NULL); pthread_cond_init(&s->cv, NULL);
    semaphores[semaphore_count++] = s;
    return s;
}
SemaphoreHandle_t xSemaphoreCreateMutex(void)
{ SemaphoreHandle_t s = xSemaphoreCreateBinary(); s->count = 1; return s; }
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks)
{
    (void)ticks; pthread_mutex_lock(&s->lock);
    while (!s->count) pthread_cond_wait(&s->cv, &s->lock);
    s->count--; pthread_mutex_unlock(&s->lock); return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t s)
{
    pthread_mutex_lock(&s->lock); s->count = 1; pthread_cond_signal(&s->cv);
    pthread_mutex_unlock(&s->lock); return pdTRUE;
}
void vSemaphoreDelete(SemaphoreHandle_t s)
{ pthread_mutex_destroy(&s->lock); pthread_cond_destroy(&s->cv); free(s); }

int64_t esp_timer_get_time(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
TickType_t xTaskGetTickCount(void) { return (TickType_t)(esp_timer_get_time() / 1000); }
void vTaskDelay(TickType_t ticks) { usleep(ticks * 1000); }
void vTaskDelete(TaskHandle_t *task) { assert(!task); pthread_exit(NULL); }
struct mock_task {pthread_t thread;};
static struct mock_task tasks[16];
static unsigned task_count;
static bool fail_task;
typedef struct {void (*entry)(void *); void *arg;} task_args_t;
static void *task_entry(void *arg)
{ task_args_t a = *(task_args_t *)arg; free(arg); a.entry(a.arg); return NULL; }
BaseType_t xTaskCreate(void (*entry)(void *), const char *name, uint32_t stack,
                       void *arg, int priority, TaskHandle_t *out)
{
    (void)name; (void)stack; (void)priority;
    if (fail_task) return pdFALSE;
    task_args_t *a = malloc(sizeof(*a)); assert(a);
    *a = (task_args_t){entry, arg};
    assert(pthread_create(&tasks[task_count].thread, NULL, task_entry, a) == 0);
    *out = &tasks[task_count++]; return pdPASS;
}
static void join_tasks(void)
{ for (unsigned i = 0; i < task_count; i++) pthread_join(tasks[i].thread, NULL); task_count = 0; }

struct mock_twai {
    bool installed;
    twai_general_config_t config;
    atomic_int state, reading, tx_count, start_count;
    atomic_uint alerts;
    twai_message_t messages[8], last_tx;
    unsigned head, tail;
    pthread_mutex_t queue_lock;
};
static struct mock_twai controllers[2];
static int fail_install = -1;
esp_err_t twai_driver_install_v2(const twai_general_config_t *g, const twai_timing_config_t *t,
                                const twai_filter_config_t *f, twai_handle_t *out)
{
    assert(g->controller_id >= 0 && g->controller_id < 2);
    assert(t->bitrate == 500000 && f->accept_all);
    if (g->controller_id == fail_install) return ESP_FAIL;
    struct mock_twai *c = &controllers[g->controller_id];
    assert(!c->installed); c->installed = true; c->config = *g;
    c->head = c->tail = 0; atomic_store(&c->state, TWAI_STATE_STOPPED);
    *out = c; return ESP_OK;
}
esp_err_t twai_start_v2(twai_handle_t c)
{
    assert(c->installed && atomic_load(&c->state) == TWAI_STATE_STOPPED);
    atomic_store(&c->state, TWAI_STATE_RUNNING); atomic_fetch_add(&c->start_count, 1);
    return ESP_OK;
}
esp_err_t twai_stop_v2(twai_handle_t c)
{ assert(c->installed); atomic_store(&c->state, TWAI_STATE_STOPPED); return ESP_OK; }
esp_err_t twai_driver_uninstall_v2(twai_handle_t c)
{
    assert(c->installed && !atomic_load(&c->reading));
    assert(atomic_load(&c->state) != TWAI_STATE_RUNNING);
    c->installed = false; return ESP_OK;
}
esp_err_t twai_receive_v2(twai_handle_t c, twai_message_t *msg, TickType_t timeout)
{
    (void)timeout; atomic_fetch_add(&c->reading, 1); usleep(1000);
    pthread_mutex_lock(&c->queue_lock);
    bool has_frame = c->head != c->tail;
    if (has_frame) *msg = c->messages[c->head++ % 8];
    pthread_mutex_unlock(&c->queue_lock);
    atomic_fetch_sub(&c->reading, 1);
    return has_frame ? ESP_OK : ESP_ERR_TIMEOUT;
}
esp_err_t twai_transmit_v2(twai_handle_t c, const twai_message_t *msg, TickType_t timeout)
{
    (void)timeout; assert(c->installed && c->config.mode == TWAI_MODE_NORMAL);
    c->last_tx = *msg; atomic_fetch_add(&c->tx_count, 1); return ESP_OK;
}
esp_err_t twai_get_status_info_v2(twai_handle_t c, twai_status_info_t *out)
{
    assert(c->installed);
    *out = (twai_status_info_t){.state = atomic_load(&c->state), .rx_missed_count = 3,
        .rx_overrun_count = 2, .bus_error_count = 1, .rx_error_counter = 4};
    return ESP_OK;
}
esp_err_t twai_read_alerts_v2(twai_handle_t c, uint32_t *alerts, TickType_t timeout)
{ (void)timeout; *alerts = atomic_exchange(&c->alerts, 0); return *alerts ? ESP_OK : ESP_ERR_TIMEOUT; }
esp_err_t twai_initiate_recovery_v2(twai_handle_t c)
{
    assert(!DASHKIT_LISTEN_ONLY && atomic_load(&c->state) == TWAI_STATE_BUS_OFF);
    atomic_store(&c->state, TWAI_STATE_STOPPED);
    atomic_store(&c->alerts, TWAI_ALERT_BUS_RECOVERED); return ESP_OK;
}

static can_tagged_frame_t frames[2];
static atomic_uint callbacks[2];
static void on_rx(const can_tagged_frame_t *frame, void *arg)
{
    assert(arg == callbacks); assert(frame->bus_id < 2);
    frames[frame->bus_id] = *frame;
    atomic_fetch_add(&callbacks[frame->bus_id], 1);
}
static void enqueue(int bus, twai_message_t msg)
{
    struct mock_twai *c = &controllers[bus];
    pthread_mutex_lock(&c->queue_lock); c->messages[c->tail++ % 8] = msg;
    pthread_mutex_unlock(&c->queue_lock);
}
static void wait_callbacks(unsigned a, unsigned b)
{
    int64_t deadline = esp_timer_get_time() + 2000000;
    while (atomic_load(&callbacks[0]) < a || atomic_load(&callbacks[1]) < b) {
        assert(esp_timer_get_time() < deadline); usleep(1000);
    }
}

int main(void)
{
    assert(CAN_MAX_DATA_LEN == 8);
    assert(!native_twai_create(NULL));
    for (int i = 0; i < 2; i++) pthread_mutex_init(&controllers[i].queue_lock, NULL);
    native_twai_config_t configs[] = {
        {.controller_id = 0, .bus_id = 0, .tx_gpio = 7, .rx_gpio = 6},
        {.controller_id = 1, .bus_id = 1, .tx_gpio = 15, .rx_gpio = 14},
    };
    native_twai_config_t invalid = configs[0]; invalid.controller_id = 2;
    assert(!native_twai_create(&invalid));
    invalid = configs[0]; invalid.tx_gpio = invalid.rx_gpio;
    assert(!native_twai_create(&invalid));
    can_interface_t *a = native_twai_create(&configs[0]);
    can_interface_t *b = native_twai_create(&configs[1]);
    assert(a && b && !native_twai_create(&configs[0]));
    a->set_rx_callback(a, on_rx, callbacks); b->set_rx_callback(b, on_rx, callbacks);
    assert(a->start(a) == ESP_ERR_INVALID_STATE);
    assert(a->init(a) == ESP_OK && a->init(a) == ESP_ERR_INVALID_STATE);
    fail_install = 1; assert(b->init(b) == ESP_FAIL);
    fail_install = -1; assert(b->init(b) == ESP_OK);
    assert(controllers[0].config.tx_io == 7 && controllers[0].config.rx_io == 6);
    assert(controllers[1].config.tx_io == 15 && controllers[1].config.rx_io == 14);
    for (int i = 0; i < 2; i++) {
        assert(controllers[i].config.mode == (DASHKIT_LISTEN_ONLY ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL));
        assert(controllers[i].config.tx_queue_len == (DASHKIT_LISTEN_ONLY ? 0 : 16));
    }
    fail_task = true; assert(a->start(a) == ESP_ERR_NO_MEM);
    assert(atomic_load(&controllers[0].state) == TWAI_STATE_STOPPED);
    fail_task = false;
    assert(a->start(a) == ESP_OK && b->start(b) == ESP_OK);
    assert(a->start(a) == ESP_ERR_INVALID_STATE);

    enqueue(0, (twai_message_t){.identifier = 0x123, .data_length_code = 8, .data = {1,2,3,4,5,6,7,8}});
    enqueue(1, (twai_message_t){.identifier = 0x1234567, .extd = true, .data_length_code = 3, .data = {9,8,7}});
    wait_callbacks(1, 1);
    assert(frames[0].bus_id == 0 && frames[0].frame.id == 0x123);
    assert(frames[0].frame.dlc == 8 && frames[0].frame.data[7] == 8 && !frames[0].frame.extended);
    assert(frames[1].bus_id == 1 && frames[1].frame.extended && frames[1].frame.id == 0x1234567);
    assert(frames[1].frame.dlc == 3 && frames[1].frame.data[2] == 7 && frames[1].frame.data[3] == 0);
    assert(!frames[0].frame.fd && !frames[1].frame.brs && frames[0].timestamp_us);
    enqueue(0, (twai_message_t){.identifier = 1, .rtr = true});
    enqueue(0, (twai_message_t){.identifier = 1, .data_length_code = 9});
    enqueue(0, (twai_message_t){.identifier = 1, .dlc_non_comp = true});
    enqueue(0, (twai_message_t){.identifier = 0, .data_length_code = 0});
    wait_callbacks(2, 1); assert(frames[0].frame.id == 0 && frames[0].frame.dlc == 0);

    can_frame_t tx = {.id = 0x321, .dlc = 8, .data = {1,2,3,4,5,6,7,8}};
    assert(a->send(a, NULL) == ESP_ERR_INVALID_ARG);
    tx.fd = true; assert(a->send(a, &tx) == ESP_ERR_NOT_SUPPORTED); tx.fd = false;
    tx.brs = true; assert(a->send(a, &tx) == ESP_ERR_NOT_SUPPORTED); tx.brs = false;
    tx.dlc = 9; assert(a->send(a, &tx) == ESP_ERR_NOT_SUPPORTED); tx.dlc = 8;
    tx.id = 0x800; assert(a->send(a, &tx) == ESP_ERR_INVALID_ARG); tx.id = 0x321;
    assert(a->send(a, &tx) == (DASHKIT_LISTEN_ONLY ? ESP_ERR_NOT_SUPPORTED : ESP_OK));
    assert(atomic_load(&controllers[0].tx_count) == (DASHKIT_LISTEN_ONLY ? 0 : 1));
    if (!DASHKIT_LISTEN_ONLY) {
        tx.extended = true; tx.id = 0x1fffffff; tx.dlc = 0;
        assert(b->send(b, &tx) == ESP_OK && controllers[1].last_tx.extd);
        tx.id++; assert(b->send(b, &tx) == ESP_ERR_INVALID_ARG);
    }
    native_twai_stats_t st;
    assert(native_twai_get_stats(a, &st) == ESP_OK);
    assert(st.received == 2 && st.skipped == 3 && st.rx_missed == 3 && st.rx_overrun == 2);
    assert(st.bus_errors == 1 && st.rx_error_counter == 4);
    assert(st.transmitted == (DASHKIT_LISTEN_ONLY ? 0 : 1));
    if (!DASHKIT_LISTEN_ONLY) {
        int starts = atomic_load(&controllers[0].start_count);
        atomic_store(&controllers[0].state, TWAI_STATE_BUS_OFF);
        atomic_store(&controllers[0].alerts, TWAI_ALERT_BUS_OFF);
        int64_t deadline = esp_timer_get_time() + 2000000;
        while (atomic_load(&controllers[0].start_count) == starts) {
            assert(esp_timer_get_time() < deadline); usleep(1000);
        }
        assert(atomic_load(&controllers[0].state) == TWAI_STATE_RUNNING);
        assert(controllers[0].config.mode == TWAI_MODE_NORMAL);
    }
    assert(a->stop(a) == ESP_OK && b->stop(b) == ESP_OK); join_tasks();
    assert(a->stop(a) == ESP_OK && native_twai_get_stats(a, &st) == ESP_ERR_INVALID_STATE);
    assert(a->init(a) == ESP_OK && a->start(a) == ESP_OK);
    assert(a->stop(a) == ESP_OK); join_tasks();
    assert(!controllers[0].installed && !controllers[1].installed);
    for (unsigned i = 0; i < semaphore_count; i++) vSemaphoreDelete(semaphores[i]);
    for (int i = 0; i < 2; i++) pthread_mutex_destroy(&controllers[i].queue_lock);
    printf("ALL NATIVE TWAI TESTS PASSED (%s)\n", DASHKIT_LISTEN_ONLY ? "listen-only" : "normal");
    return 0;
}
