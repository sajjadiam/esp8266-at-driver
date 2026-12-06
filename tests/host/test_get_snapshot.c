/** @file test_get_snapshot.c
 * @brief Owner-only snapshot tests; injected observations are not firmware evidence.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned calls;

static esp8266_rx_result_t rx(void *context, uint8_t *destination, size_t capacity)
{
    (void)context; (void)destination; (void)capacity;
    ++calls;
    return (esp8266_rx_result_t){0};
}

static esp8266_tx_result_t tx(void *context, const uint8_t *source, size_t length)
{
    (void)context; (void)source; (void)length;
    ++calls;
    return (esp8266_tx_result_t){0};
}

static uint32_t clock_now(void *context)
{
    (void)context;
    ++calls;
    return 17u;
}

static const esp8266_port_t port = {.required = {rx, tx, clock_now}};

/* Compare the complete object representation only to itself before/after a read. */
static esp8266_snapshot_t capture(const esp8266_handle_t *handle)
{
    unsigned char before[sizeof(*handle)];
    esp8266_snapshot_t snapshot;
    const unsigned prior_calls = calls;
    memcpy(before, handle, sizeof(before));
    memset(&snapshot, 0xA5, sizeof(snapshot));
    assert(esp8266_get_snapshot(handle, &snapshot) == ESP8266_OK);
    assert(memcmp(before, handle, sizeof(before)) == 0);
    assert(calls == prior_calls);
    assert(snapshot.capabilities.software_enabled == handle->config.features);
    return snapshot;
}

static void reject(const esp8266_handle_t *handle, esp8266_status_t expected)
{
    esp8266_snapshot_t snapshot;
    unsigned char before[sizeof(snapshot)];
    unsigned char handle_before[sizeof(*handle)];
    const unsigned prior_calls = calls;
    if (handle) {
        memcpy(handle_before, handle, sizeof(handle_before));
    }
    memset(&snapshot, 0xA5, sizeof(snapshot));
    memcpy(before, &snapshot, sizeof(before));
    assert(esp8266_get_snapshot(handle, &snapshot) == expected);
    assert(memcmp(before, &snapshot, sizeof(before)) == 0);
    if (handle) {
        assert(memcmp(handle_before, handle, sizeof(handle_before)) == 0);
    }
    assert(calls == prior_calls);
}

static void test_init_snapshot(void)
{
    uint8_t memory[3][16];
    const esp8266_config_t config = {
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {.line = {memory[0], 16u}, .command = {memory[1], 16u},
                      .rx_chunk = {memory[2], 16u}},
        .timeouts = {1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u},
        .attach_mode = ESP8266_ATTACH_CLEAN_SESSION
    };
    esp8266_handle_t handle = {0};
    reject(NULL, ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_get_snapshot(&handle, NULL) == ESP8266_ERROR_INVALID_ARG);
    reject(&handle, ESP8266_ERROR_NOT_INITIALIZED);
    handle.state = ESP8266_STATE_READY;
    reject(&handle, ESP8266_ERROR_INVALID_STATE);
    handle.state = ESP8266_STATE_UNINITIALIZED;
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    const esp8266_snapshot_t snapshot = capture(&handle);
    assert(snapshot.state == ESP8266_STATE_UNSYNCHRONIZED && !snapshot.synchronized);
    assert(snapshot.timestamp_ms == 0u && snapshot.session_id == 0u);
    assert(snapshot.capabilities.software_compiled == ESP8266_SW_COMPILED);
    assert(snapshot.capabilities.software_enabled == 0u);
    assert(snapshot.capabilities.hardware == 0u);
    assert(snapshot.capabilities.firmware.known == 0u);
    assert(snapshot.capabilities.firmware.supported == 0u);
    assert(!snapshot.fault.valid && !snapshot.event_loss && !snapshot.dropped_events);
    assert(snapshot.transaction.state == ESP8266_TRANSACTION_IDLE);
    assert(!snapshot.transaction.active && !snapshot.transaction.result_pending);
    assert(!snapshot.transaction.deadline_valid && !snapshot.transaction.transaction_id);
#if ESP8266_ENABLE_WIFI || ESP8266_ENABLE_NETWORK
    assert(!snapshot.network.configuration_valid && !snapshot.network.connection_table_valid);
    assert(!snapshot.network.tracked_connections && !snapshot.network.open_connections);
    assert(snapshot.network.wifi_mode == ESP8266_WIFI_MODE_UNKNOWN);
    assert(snapshot.network.connection_mode == ESP8266_CONNECTION_MODE_UNKNOWN);
#endif
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    reject(&handle, ESP8266_ERROR_NOT_INITIALIZED);
}

static esp8266_handle_t observed(void)
{
    return (esp8266_handle_t){
        .port = &port, .state = ESP8266_STATE_READY, .synchronized = true,
        .session_id = 7u, .last_process_ms = UINT32_MAX,
        .firmware_caps = {.known = ESP8266_FW_BASE_AT | ESP8266_FW_TCP_CLIENT,
                          .supported = ESP8266_FW_BASE_AT},
        .dropped_events = UINT32_MAX, .event_loss = true,
        .last_error = ESP8266_ERROR_UART,
        .fault = {.timestamp_ms = 9u, .session_id = 6u, .transaction_id = 11u,
                  .status = ESP8266_ERROR_UART, .source = ESP8266_ERROR_SOURCE_UART,
                  .uart_faults = ESP8266_RX_OVERRUN, .valid = true, .latched = true}
    };
}

static void test_observation(void)
{
    esp8266_port_t declared = port;
    declared.capabilities = ESP8266_HW_FLOW;
    esp8266_handle_t handle = observed();
    handle.port = &declared;
    for (unsigned state = ESP8266_STATE_UNSYNCHRONIZED; state <= ESP8266_STATE_FAULT; ++state) {
        handle.state = (esp8266_state_t)state;
        handle.synchronized = state == ESP8266_STATE_READY;
        const esp8266_snapshot_t s = capture(&handle);
        assert(s.state == handle.state && s.synchronized == handle.synchronized);
        assert(s.session_id == 7u && s.timestamp_ms == UINT32_MAX);
        assert(s.capabilities.hardware == ESP8266_HW_FLOW);
        assert(s.capabilities.firmware.known == handle.firmware_caps.known);
        assert(s.capabilities.firmware.supported == handle.firmware_caps.supported);
        assert(s.last_error == ESP8266_ERROR_UART && s.fault.status == ESP8266_ERROR_UART);
        assert(s.fault.valid && s.fault.latched && s.fault.session_id == 6u);
        assert(s.fault.timestamp_ms == 9u && s.fault.transaction_id == 11u);
        assert(s.fault.source == ESP8266_ERROR_SOURCE_UART && s.fault.uart_faults);
        assert(s.event_loss && s.dropped_events == UINT32_MAX);
    }
}

/* Expected order comes from original non-wrapped relative offsets, not the implementation. */
static void test_deadlines(void)
{
    static const uint32_t origins[] = {0u, 1u, UINT32_MAX - 5u, UINT32_MAX};
    static const uint32_t offsets[] = {0u, 1u, 5u, 6u, 100u, ESP8266_INTERVAL_MAX};
    esp8266_handle_t handle = observed();
    handle.terminal.state = ESP8266_MAILBOX_RESERVED;
    handle.transaction = (esp8266_transaction_context_t){
        .state = ESP8266_TRANSACTION_PAYLOAD_TX, .id = 42u,
        .command_offset = 16u, .payload_offset = 123u
    };
    unsigned count = 0u;
    for (size_t i = 0u; i < sizeof(origins) / sizeof(*origins); ++i) {
        for (size_t p = 0u; p < sizeof(offsets) / sizeof(*offsets); ++p) {
            for (size_t o = 0u; o < sizeof(offsets) / sizeof(*offsets); ++o) {
                for (unsigned armed = 0u; armed < 4u; ++armed) {
                    esp8266_transaction_context_t *t = &handle.transaction;
                    t->started_ms = origins[i];
                    t->phase_deadline_ms = (uint32_t)(origins[i] + offsets[p]);
                    t->overall_deadline_ms = (uint32_t)(origins[i] + offsets[o]);
                    t->phase_deadline_valid = (armed & 1u) != 0u;
                    t->overall_deadline_valid = (armed & 2u) != 0u;
                    const esp8266_transaction_snapshot_t s = capture(&handle).transaction;
                    assert(s.active && !s.result_pending && s.transaction_id == 42u);
                    assert(s.state == t->state && s.started_ms == origins[i]);
                    assert(s.command_bytes_accepted == 16u && s.payload_bytes_accepted == 123u);
                    assert(s.deadline_valid == (armed != 0u));
                    const uint32_t expected = armed == 0u ? 0u :
                        armed == 1u ? t->phase_deadline_ms :
                        armed == 2u ? t->overall_deadline_ms :
                        offsets[p] < offsets[o] ? t->phase_deadline_ms : t->overall_deadline_ms;
                    assert(s.deadline_ms == expected);
                    ++count;
                }
            }
        }
    }
    printf("%u deadline combinations; ", count);
}

static void test_terminal(void)
{
    esp8266_handle_t handle = observed();
    handle.state = ESP8266_STATE_FAULT;
    handle.synchronized = false;
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
    handle.transaction.state = ESP8266_TRANSACTION_TERMINAL;
    handle.terminal.result = (esp8266_transaction_result_t){
        .transaction_id = 42u, .session_id = 6u, .bytes_accepted = 123u,
        .status = ESP8266_ERROR_TIMEOUT, .outcome = ESP8266_OUTCOME_UNKNOWN
    };
    esp8266_transaction_snapshot_t s = capture(&handle).transaction;
    assert(s.result_pending && !s.active && s.transaction_id == 42u);
    assert(s.payload_bytes_accepted == 123u && !s.command_bytes_accepted);
    assert(!s.started_ms && !s.deadline_valid && !s.deadline_ms);
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&handle, &result) == ESP8266_OK);
    assert(result.transaction_id == 42u && result.bytes_accepted == 123u);
    const esp8266_snapshot_t after = capture(&handle);
    assert(after.state == ESP8266_STATE_FAULT && after.fault.latched);
    s = after.transaction;
    assert(s.state == ESP8266_TRANSACTION_IDLE && !s.active && !s.result_pending);
    assert(!s.transaction_id && !s.payload_bytes_accepted && !s.deadline_valid);
}

#if ESP8266_ENABLE_WIFI || ESP8266_ENABLE_NETWORK
static void test_network(void)
{
    esp8266_handle_t handle = observed();
#if ESP8266_ENABLE_WIFI
    handle.wifi = (esp8266_wifi_context_t){
        .mode = ESP8266_WIFI_MODE_STATION, .station = ESP8266_WIFI_STATE_GOT_IP
    };
    esp8266_network_snapshot_t s = capture(&handle).network;
    assert(s.wifi_mode == ESP8266_WIFI_MODE_UNKNOWN && !s.configuration_valid);
    handle.config.features |= ESP8266_FEATURE_WIFI;
    s = capture(&handle).network;
    assert(s.wifi_mode == ESP8266_WIFI_MODE_STATION);
    assert(s.station_state == ESP8266_WIFI_STATE_GOT_IP && s.configuration_valid);
#endif
#if ESP8266_ENABLE_NETWORK
    const uint32_t transports = ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS;
    handle.config.features |= ESP8266_SW_COMPILED & transports;
    reject(&handle, ESP8266_ERROR_INVALID_STATE);
    esp8266_connection_t records[5] = {0};
    handle.config.network.connections = (esp8266_connection_storage_t){records, 5u};
    handle.network = (esp8266_network_context_t){
        .mode = ESP8266_CONNECTION_MODE_MULTIPLE, .rx_mode = ESP8266_RX_MODE_ACTIVE,
        .table_valid = true
    };
    for (size_t i = 0u; i < 5u; ++i) {
        records[i].handle = (esp8266_connection_handle_t){
            .session_id = 7u, .generation = 1u, .link_id = (esp8266_link_id_t)i
        };
        records[i].state = ESP8266_CONNECTION_OPEN;
    }
    records[1].state = ESP8266_CONNECTION_CLOSED;
    records[2].handle.session_id = 6u;
    records[3].handle.generation = 0u;
    records[4].state = ESP8266_CONNECTION_OPENING;
    unsigned char before[sizeof(records)];
    memcpy(before, records, sizeof(before));
    esp8266_network_snapshot_t n = capture(&handle).network;
    assert(n.tracked_connections == 3u && n.open_connections == 1u);
    assert(n.connection_table_valid && n.configuration_valid);
    assert(n.connection_mode == ESP8266_CONNECTION_MODE_MULTIPLE);
    assert(n.rx_mode == ESP8266_RX_MODE_ACTIVE);
    handle.network.table_valid = false;
    n = capture(&handle).network;
    assert(n.tracked_connections == 3u && !n.open_connections && !n.connection_table_valid);
    handle.network.table_valid = true;
    handle.network.rx_mode = ESP8266_RX_MODE_UNKNOWN;
    assert(!capture(&handle).network.configuration_valid);
    handle.state = ESP8266_STATE_RECOVERING;
    handle.synchronized = false;
    n = capture(&handle).network;
    assert(n.tracked_connections == 3u && !n.open_connections && !n.connection_table_valid);
    assert(!n.configuration_valid);
    handle.session_id = 8u;
    assert(!capture(&handle).network.tracked_connections);
    assert(memcmp(before, records, sizeof(before)) == 0);
    handle.config.network.connections.capacity = SIZE_MAX;
    reject(&handle, ESP8266_ERROR_INVALID_STATE);
#endif
}
#endif

int main(void)
{
    test_init_snapshot();
    test_observation();
    test_deadlines();
    test_terminal();
#if ESP8266_ENABLE_WIFI || ESP8266_ENABLE_NETWORK
    test_network();
#endif
    assert(calls == 0u);
    puts("snapshot tests PASS; zero callbacks");
    return 0;
}
