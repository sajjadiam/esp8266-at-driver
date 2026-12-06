/** @file test_take_event.c
 * @brief Owner-only FIFO consumption tests with injected queue geometry and real producers.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_EVENT_QUEUE
#define TEST_CAPACITY 8u

typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    esp8266_event_t records[TEST_CAPACITY];
    uint8_t memory[3][32];
    unsigned calls;
} fixture_t;

static esp8266_time_t clock_now(void *context)
{
    ++((fixture_t *)context)->calls;
    return 17u;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *destination, size_t capacity)
{
    (void)destination;
    (void)capacity;
    ++((fixture_t *)context)->calls;
    return (esp8266_rx_result_t){0};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *source, size_t length)
{
    (void)source;
    (void)length;
    ++((fixture_t *)context)->calls;
    return (esp8266_tx_result_t){0};
}

static void setup(fixture_t *f, size_t capacity)
{
    *f = (fixture_t){0};
    f->port.context = f;
    f->port.required = (esp8266_required_ops_t){read_rx, write_tx, clock_now};
    const esp8266_config_t config = {
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {.line = {f->memory[0], 32u}, .command = {f->memory[1], 32u},
                      .rx_chunk = {f->memory[2], 32u}},
        .timeouts = {1u, 2u, 1u, 1u, 3u, 10u, 1u, 8u},
        .features = ESP8266_FEATURE_EVENT_QUEUE,
        .event_storage = {f->records, capacity},
        .attach_mode = ESP8266_ATTACH_CLEAN_SESSION
    };
    assert(esp8266_init(&f->handle, &config, &f->port) == ESP8266_OK);
    assert(f->calls == 0u);
    f->handle.session_id = 7u;
    f->handle.event_loss = true;
    f->handle.dropped_events = 99u;
    f->handle.fault.valid = true;
    f->handle.tx_quiescence_required = true;
    f->handle.terminal.state = ESP8266_MAILBOX_PENDING;
    f->handle.terminal.result.transaction_id = 72u;
    f->handle.transaction.state = ESP8266_TRANSACTION_TERMINAL;
    for (size_t i = 0u; i < TEST_CAPACITY; ++i) {
        f->records[i] = (esp8266_event_t){
            .type = ESP8266_EVENT_COMMAND_COMPLETED,
            .timestamp_ms = UINT32_MAX - (uint32_t)i,
            .session_id = 6u,
            .data.transaction_id = (uint32_t)i + 100u
        };
    }
}

static void reject(fixture_t *f, esp8266_status_t expected)
{
    unsigned char before[sizeof(*f)];
    esp8266_event_t output = {.type = ESP8266_EVENT_ERROR, .timestamp_ms = 9u};
    unsigned char output_before[sizeof(output)];
    memcpy(before, f, sizeof(before));
    memcpy(output_before, &output, sizeof(output));
    assert(esp8266_take_event(&f->handle, &output) == expected);
    assert(memcmp(before, f, sizeof(before)) == 0);
    assert(memcmp(output_before, &output, sizeof(output)) == 0);
}

static void test_rejections(void)
{
    fixture_t f;
    setup(&f, 1u);
    esp8266_event_t output = {0};
    assert(esp8266_take_event(NULL, &output) == ESP8266_ERROR_INVALID_ARG);
    unsigned char before[sizeof(f)];
    memcpy(before, &f, sizeof(before));
    assert(esp8266_take_event(&f.handle, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(memcmp(before, &f, sizeof(before)) == 0);
    f.handle.state = ESP8266_STATE_UNINITIALIZED;
    reject(&f, ESP8266_ERROR_NOT_INITIALIZED);
    f.handle.state = ESP8266_STATE_FAULT;
    f.handle.port = NULL;
    reject(&f, ESP8266_ERROR_INVALID_STATE);
    f.handle.port = &f.port;
    f.handle.config.features = 0u;
    reject(&f, ESP8266_ERROR_UNSUPPORTED);
    f.handle.config.features = ESP8266_FEATURE_EVENT_QUEUE;
    f.handle.config.event_storage.data = NULL;
    reject(&f, ESP8266_ERROR_INVALID_STATE);
    f.handle.config.event_storage.data = f.records;
    f.handle.config.event_storage.capacity = 0u;
    reject(&f, ESP8266_ERROR_INVALID_STATE);
    f.handle.config.event_storage.capacity = SIZE_MAX;
    reject(&f, ESP8266_ERROR_INVALID_STATE);
    f.handle.config.event_storage.capacity = 1u;
    f.handle.event_queue.count = 1u;
    memcpy(before, &f, sizeof(before));
    assert(esp8266_take_event(&f.handle, &f.records[0]) == ESP8266_ERROR_INVALID_ARG);
    assert(memcmp(before, &f, sizeof(before)) == 0);
}

/* Compare the complete record's active payload; never compare struct padding for equality. */
static void check_completion(const esp8266_event_t *actual, const esp8266_event_t *expected)
{
    assert(actual->type == ESP8266_EVENT_COMMAND_COMPLETED);
    assert(actual->type == expected->type && actual->session_id == expected->session_id);
    assert(actual->timestamp_ms == expected->timestamp_ms);
    assert(actual->data.transaction_id == expected->data.transaction_id);
}

static void consume(fixture_t *f)
{
    const size_t tail = f->handle.event_queue.tail;
    const size_t capacity = f->handle.config.event_storage.capacity;
    const esp8266_event_t expected = f->records[tail];
    unsigned char before[sizeof(*f)];
    memcpy(before, f, sizeof(before));
    const size_t next = (tail + 1u) % capacity;
    const size_t count = f->handle.event_queue.count - 1u;
    const size_t base = offsetof(fixture_t, handle) + offsetof(esp8266_handle_t, event_queue);
    memcpy(before + base + offsetof(esp8266_event_queue_context_t, tail), &next, sizeof(next));
    memcpy(before + base + offsetof(esp8266_event_queue_context_t, count), &count, sizeof(count));
    esp8266_event_t output = {0};
    assert(esp8266_take_event(&f->handle, &output) == ESP8266_OK);
    check_completion(&output, &expected);
    assert(memcmp(before, f, sizeof(before)) == 0);
}

/* Exhaust small queue geometries, including out-of-range and inconsistent indices. */
static unsigned test_geometry(void)
{
    unsigned cases = 0u;
    for (size_t capacity = 1u; capacity <= TEST_CAPACITY; ++capacity) {
        for (size_t head = 0u; head <= capacity + 1u; ++head) {
            for (size_t tail = 0u; tail <= capacity + 1u; ++tail) {
                for (size_t count = 0u; count <= capacity + 1u; ++count) {
                    fixture_t f;
                    setup(&f, capacity);
                    f.handle.event_queue = (esp8266_event_queue_context_t){head, tail, count};
                    if (head >= capacity || tail >= capacity || count > capacity ||
                        head != (tail + count) % capacity) {
                        reject(&f, ESP8266_ERROR_INVALID_STATE);
                    } else if (!count) {
                        reject(&f, ESP8266_ERROR_NO_DATA);
                    } else {
                        consume(&f);
                    }
                    ++cases;
                }
            }
        }
    }
    return cases;
}

static void test_lifecycle(void)
{
    for (unsigned state = ESP8266_STATE_UNSYNCHRONIZED;
         state <= ESP8266_STATE_FAULT; ++state) {
        fixture_t f;
        setup(&f, 3u);
        f.handle.state = (esp8266_state_t)state;
        f.handle.event_queue = (esp8266_event_queue_context_t){2u, 2u, 3u};
        consume(&f);
        consume(&f);
        consume(&f);
        reject(&f, ESP8266_ERROR_NO_DATA);
        assert(f.handle.event_loss && f.handle.dropped_events == 99u);
        assert(f.handle.terminal.state == ESP8266_MAILBOX_PENDING);
    }
}

/* Actual cancellation publishes events; injected transaction setup is not a real AT operation. */
static void publish(fixture_t *f, esp8266_transaction_id_t id)
{
    esp8266_handle_t *h = &f->handle;
    h->transaction = (esp8266_transaction_context_t){
        .state = ESP8266_TRANSACTION_COMMAND_TX, .id = id, .session_id = h->session_id
    };
    h->terminal.state = ESP8266_MAILBOX_RESERVED;
    assert(esp8266_cancel(h, id) == ESP8266_PENDING);
}

static void take_terminal(fixture_t *f, esp8266_transaction_id_t id)
{
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f->handle, &result) == ESP8266_OK);
    assert(result.transaction_id == id && result.status == ESP8266_ERROR_CANCELED);
}

static void take_id(fixture_t *f, esp8266_transaction_id_t id)
{
    esp8266_event_t event;
    const unsigned calls = f->calls;
    assert(esp8266_take_event(&f->handle, &event) == ESP8266_OK);
    assert(event.type == ESP8266_EVENT_COMMAND_COMPLETED && event.data.transaction_id == id);
    assert(event.session_id == 7u && event.timestamp_ms == 17u);
    assert(f->calls == calls);
}

static void test_producer(void)
{
    fixture_t f;
    setup(&f, 3u);
    f.handle.state = ESP8266_STATE_READY;
    f.handle.tx_quiescence_required = false;
    f.handle.event_loss = false;
    f.handle.dropped_events = UINT32_MAX - 1u;
    for (uint32_t id = 1u; id <= 4u; ++id) {
        publish(&f, id);
        take_terminal(&f, id);
    }
    assert(f.handle.event_queue.count == 3u);
    assert(f.handle.event_loss && f.handle.dropped_events == UINT32_MAX);
    publish(&f, 5u); /* Full: lose event, retain result. */
    take_id(&f, 1u);
    assert(f.handle.terminal.state == ESP8266_MAILBOX_PENDING);
    take_terminal(&f, 5u);
    publish(&f, 6u); /* Reuse slot zero after wrap. */
    take_terminal(&f, 6u);
    take_id(&f, 2u);
    take_id(&f, 3u);
    take_id(&f, 6u);
    reject(&f, ESP8266_ERROR_NO_DATA);
    assert(f.handle.event_loss && f.handle.dropped_events == UINT32_MAX);
    assert(f.handle.event_queue.head == 1u && f.handle.event_queue.tail == 1u);
    assert(f.calls == 6u);
}

/* Verify a different union arm from the actual start producer. */
static void test_start_event(void)
{
#if ESP8266_ENABLE_PROFILE_ESP_AT_2_3 || ESP8266_ENABLE_PROFILE_ESP_AT_2_2 || \
    ESP8266_ENABLE_PROFILE_NONOS_AT
    fixture_t f;
    setup(&f, 1u);
    f.handle.session_id = 0u;
    f.handle.tx_quiescence_required = false;
    f.handle.terminal = (esp8266_terminal_mailbox_t){0};
    f.handle.transaction = (esp8266_transaction_context_t){0};
    const char *const commands[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"};
    f.handle.config.command_table = (esp8266_command_table_t){commands, 3u};
    assert(esp8266_start(&f.handle) == ESP8266_PENDING);
    esp8266_event_t event;
    assert(esp8266_take_event(&f.handle, &event) == ESP8266_OK);
    assert(event.type == ESP8266_EVENT_STATE_CHANGED && event.session_id == 0u);
    assert(event.timestamp_ms == 17u && f.calls == 1u);
    assert(event.data.state.previous == ESP8266_STATE_UNSYNCHRONIZED);
    assert(event.data.state.current == ESP8266_STATE_PROBING);
    assert(f.handle.state == ESP8266_STATE_PROBING);
    reject(&f, ESP8266_ERROR_NO_DATA);
#endif
}
#endif

int main(void)
{
#if ESP8266_ENABLE_EVENT_QUEUE
    test_rejections();
    const unsigned cases = test_geometry();
    test_lifecycle();
    test_producer();
    test_start_event();
    printf("API 09 PASS: %u injected geometries; FIFO, isolation, producers\n", cases);
#else
    puts("API 09 excluded by ESP8266_ENABLE_EVENT_QUEUE=0");
#endif
    return 0;
}
