/**
 * @file test_deinit.c
 * @brief Host tests for API 02; later state machine states are injected in tests only.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp8266.h"

typedef struct {
    unsigned int query_calls;
    unsigned int other_calls;
    esp8266_io_status_t query_status;
} test_backend_t;

/* Count unexpected RX access. */
static esp8266_rx_result_t test_rx(void *context, uint8_t *destination, size_t capacity)
{
    test_backend_t *backend = context;
    (void)destination;
    (void)capacity;
    ++backend->other_calls;
    return (esp8266_rx_result_t){0};
}

/* Count unexpected TX access. */
static esp8266_tx_result_t test_tx(void *context, const uint8_t *source, size_t length)
{
    test_backend_t *backend = context;
    (void)source;
    (void)length;
    ++backend->other_calls;
    return (esp8266_tx_result_t){0};
}

/* Count unexpected clock access. */
static uint32_t test_clock(void *context)
{
    test_backend_t *backend = context;
    ++backend->other_calls;
    return 0u;
}

/* Count unexpected abort requests. */
static esp8266_io_status_t test_abort(void *context)
{
    test_backend_t *backend = context;
    ++backend->other_calls;
    return ESP8266_IO_OK;
}

/* Count unexpected physical control changes. */
static esp8266_io_status_t test_control(void *context, bool value)
{
    test_backend_t *backend = context;
    (void)value;
    ++backend->other_calls;
    return ESP8266_IO_OK;
}

/* Return injected quiescence evidence. */
static esp8266_io_status_t test_idle(void *context)
{
    test_backend_t *backend = context;
    ++backend->query_calls;
    return backend->query_status;
}

/* Create a port whose optional query may be authorized or unauthorized. */
static esp8266_port_t test_port(test_backend_t *backend, bool authorized)
{
    return (esp8266_port_t){
        .context = backend,
        .required = {test_rx, test_tx, test_clock},
        .optional = {
            .query_tx_idle = test_idle, .request_abort = test_abort,
            .set_reset_asserted = test_control, .set_enabled = test_control,
            .set_powered = test_control
        },
        .capabilities = ESP8266_HW_ABORT | ESP8266_HW_RESET | ESP8266_HW_ENABLE |
                        ESP8266_HW_POWER | (authorized ? ESP8266_HW_TX_QUIESCENCE : 0u),
        .timing = {1u, 1u, 1u, 1u}
    };
}

/* Build a minimal valid configuration. */
static esp8266_config_t test_config(uint8_t memory[3][32])
{
    return (esp8266_config_t){
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {
            .line = {memory[0], 32u}, .command = {memory[1], 32u},
            .rx_chunk = {memory[2], 32u}
        },
        .timeouts = {1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u},
        .attach_mode = ESP8266_ATTACH_CLEAN_SESSION
    };
}

/* Verify fresh bind/unbind, no callbacks, repeat rejection and reinitialization. */
static void test_lifecycle(void)
{
    uint8_t memory[3][32] = {{0}};
    test_backend_t backend = {0};
    const esp8266_port_t port = test_port(&backend, false);
    const esp8266_config_t config = test_config(memory);
    esp8266_handle_t handle = {0};
    assert(esp8266_deinit(NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_deinit(&handle) == ESP8266_ERROR_NOT_INITIALIZED);
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    assert(!handle.tx_quiescence_required);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    assert(handle.state == ESP8266_STATE_UNINITIALIZED && !handle.port);
    assert(!handle.config.workspace.line.data && !handle.session_id);
    assert(!handle.next_transaction_id && !handle.tx_quiescence_required);
    assert(esp8266_deinit(&handle) == ESP8266_ERROR_NOT_INITIALIZED);
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    assert(backend.query_calls == 0u && backend.other_calls == 0u);
}

/* One synthetic state combination; no future engine behavior is claimed. */
static void test_case(unsigned int mask, esp8266_state_t state,
                      esp8266_transaction_state_t phase, esp8266_mailbox_state_t mailbox)
{
    uint8_t memory[3][32];
    unsigned char before[sizeof(esp8266_handle_t)];
    memset(memory, 0xa5, sizeof(memory));
    test_backend_t backend = {.query_status = (esp8266_io_status_t)((mask >> 3u) & 3u)};
    const bool authorized = (mask & 1u) != 0u;
    const bool uncertain = (mask & 2u) != 0u;
    const bool deadline = (mask & 4u) != 0u;
    const esp8266_port_t port = test_port(&backend, authorized);
    const esp8266_config_t config = test_config(memory);
    esp8266_handle_t handle = {0};
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    handle.state = state;
    handle.transaction.state = phase;
    handle.terminal.state = mailbox;
    handle.recovery.deadline_valid = deadline;
    handle.tx_quiescence_required = uncertain;
    memcpy(before, &handle, sizeof(handle));
    const bool busy = state == ESP8266_STATE_PROBING || state == ESP8266_STATE_RECOVERING ||
                      phase != ESP8266_TRANSACTION_IDLE || mailbox != ESP8266_MAILBOX_EMPTY ||
                      deadline;
    esp8266_status_t expected = ESP8266_OK;
    if (busy) {
        expected = ESP8266_ERROR_BUSY;
    } else if (uncertain && !authorized) {
        expected = ESP8266_ERROR_UNSUPPORTED;
    } else if (uncertain && backend.query_status != ESP8266_IO_OK) {
        expected = backend.query_status == ESP8266_IO_BUSY ? ESP8266_ERROR_BUSY :
                   ESP8266_ERROR_PORT;
    }
    assert(esp8266_deinit(&handle) == expected);
    if (expected == ESP8266_OK) {
        assert(!handle.port && !handle.profile && !handle.tx_quiescence_required);
        assert(handle.state == ESP8266_STATE_UNINITIALIZED && !handle.session_id);
    } else {
        assert(memcmp(before, &handle, sizeof(handle)) == 0);
    }
    assert(backend.query_calls == (unsigned int)(!busy && uncertain && authorized));
    assert(backend.other_calls == 0u);
    for (size_t i = 0u; i < sizeof(memory); ++i) {
        assert(((const unsigned char *)memory)[i] == 0xa5u);
    }
}

/* Retry a busy or failed quiescence observation without losing ownership. */
static void test_retry(void)
{
    uint8_t memory[3][32] = {{0}};
    test_backend_t backend = {.query_status = ESP8266_IO_BUSY};
    const esp8266_port_t port = test_port(&backend, true);
    const esp8266_config_t config = test_config(memory);
    esp8266_handle_t handle = {0};
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    handle.tx_quiescence_required = true;
    assert(esp8266_deinit(&handle) == ESP8266_ERROR_BUSY);
    backend.query_status = ESP8266_IO_ERROR;
    assert(esp8266_deinit(&handle) == ESP8266_ERROR_PORT);
    backend.query_status = ESP8266_IO_OK;
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    assert(backend.query_calls == 3u && !backend.other_calls);
}

/* Keep diagnostics and optional event storage intact on unbind. */
static void test_optional_storage(void)
{
    uint8_t memory[3][32] = {{0}};
    test_backend_t backend = {0};
    const esp8266_port_t port = test_port(&backend, false);
    esp8266_config_t config = test_config(memory);
    esp8266_handle_t handle = {0};
#if ESP8266_ENABLE_NETWORK
    esp8266_connection_t records[1] = {0};
#if ESP8266_ENABLE_TCP
    config.features |= ESP8266_FEATURE_TCP;
#elif ESP8266_ENABLE_UDP
    config.features |= ESP8266_FEATURE_UDP;
#else
    config.features |= ESP8266_FEATURE_TLS;
#endif
    config.network.connections = (esp8266_connection_storage_t){records, 1u};
    config.network.max_rx_chunk_size = 32u;
    config.network.max_tx_chunk_size = 32u;
#endif
#if ESP8266_ENABLE_STATISTICS
    esp8266_statistics_t statistics = {0};
    config.statistics = &statistics;
    config.features |= ESP8266_FEATURE_STATISTICS;
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[1] = {0};
    config.event_storage = (esp8266_event_storage_t){events, 1u};
    config.features |= ESP8266_FEATURE_EVENT_QUEUE;
#endif
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
#if ESP8266_ENABLE_NETWORK
    records[0].handle.generation = 5u;
#endif
#if ESP8266_ENABLE_STATISTICS
    statistics.uart.rx_bytes = 123u;
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    events[0].timestamp_ms = 456u;
    handle.event_queue.count = 1u;
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
    handle.auto_recovery_due_valid = true;
#endif
    assert(esp8266_deinit(&handle) == ESP8266_OK);
#if ESP8266_ENABLE_NETWORK
    assert(records[0].handle.generation == 5u);
#endif
#if ESP8266_ENABLE_STATISTICS
    assert(statistics.uart.rx_bytes == 123u);
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    assert(events[0].timestamp_ms == 456u && !handle.event_queue.count);
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
    assert(!handle.auto_recovery_due_valid);
#endif
    assert(!backend.query_calls && !backend.other_calls);
}

int main(void)
{
    unsigned int cases = 0u;
    test_lifecycle();
    test_retry();
    test_optional_storage();
    for (unsigned int state = ESP8266_STATE_UNSYNCHRONIZED;
         state <= ESP8266_STATE_FAULT; ++state) {
        for (unsigned int phase = ESP8266_TRANSACTION_IDLE;
             phase <= ESP8266_TRANSACTION_TERMINAL; ++phase) {
            for (unsigned int mailbox = ESP8266_MAILBOX_EMPTY;
                 mailbox <= ESP8266_MAILBOX_PENDING; ++mailbox) {
                for (unsigned int mask = 0u; mask < 32u; ++mask) {
                    test_case(mask, (esp8266_state_t)state, (esp8266_transaction_state_t)phase,
                              (esp8266_mailbox_state_t)mailbox);
                    ++cases;
                }
            }
        }
    }
    printf("PASS: %u injected state combinations + 3 test groups\n", cases);
    return 0;
}
