/**
 * @file test_get_statistics.c
 * @brief Optional statistics getter; injected records are not producer evidence.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_STATISTICS

static unsigned calls;

static esp8266_rx_result_t rx(void *context, uint8_t *destination, size_t capacity)
{
    (void)context;
    (void)destination;
    (void)capacity;
    ++calls;
    return (esp8266_rx_result_t){0};
}

static esp8266_tx_result_t tx(void *context, const uint8_t *source, size_t length)
{
    (void)context;
    (void)source;
    (void)length;
    ++calls;
    return (esp8266_tx_result_t){0};
}

static uint32_t clock_now(void *context)
{
    (void)context;
    ++calls;
    return 0u;
}

static const esp8266_port_t port = {.required = {rx, tx, clock_now}};

/* Compare semantic members, not unspecified padding. */
static void assert_record(const esp8266_statistics_t *actual,
                          const esp8266_statistics_t *expected)
{
    assert(actual->uart.rx_bytes == expected->uart.rx_bytes);
    assert(actual->uart.tx_accepted_bytes == expected->uart.tx_accepted_bytes);
    assert(actual->uart.rx_calls == expected->uart.rx_calls);
    assert(actual->uart.tx_calls == expected->uart.tx_calls);
    assert(actual->uart.rx_overruns == expected->uart.rx_overruns);
    assert(actual->uart.rx_errors == expected->uart.rx_errors);
    assert(actual->uart.tx_errors == expected->uart.tx_errors);
    assert(actual->uart.tx_busy_count == expected->uart.tx_busy_count);
    assert(actual->transaction.accepted == expected->transaction.accepted);
    assert(actual->transaction.completed == expected->transaction.completed);
    assert(actual->transaction.succeeded == expected->transaction.succeeded);
    assert(actual->transaction.failed == expected->transaction.failed);
    assert(actual->transaction.timeouts == expected->transaction.timeouts);
    assert(actual->transaction.canceled == expected->transaction.canceled);
    assert(actual->transaction.unknown_outcomes == expected->transaction.unknown_outcomes);
    assert(actual->transaction.busy_rejections == expected->transaction.busy_rejections);
    assert(actual->transaction.firmware_errors == expected->transaction.firmware_errors);
    assert(actual->transaction.max_duration_ms == expected->transaction.max_duration_ms);
    assert(actual->parser.lines_processed == expected->parser.lines_processed);
    assert(actual->parser.frames_processed == expected->parser.frames_processed);
    assert(actual->parser.malformed_headers == expected->parser.malformed_headers);
    assert(actual->parser.invalid_lengths == expected->parser.invalid_lengths);
    assert(actual->parser.line_overflows == expected->parser.line_overflows);
    assert(actual->parser.discarded_bytes == expected->parser.discarded_bytes);
    assert(actual->parser.unknown_messages == expected->parser.unknown_messages);
    assert(actual->parser.synchronization_losses == expected->parser.synchronization_losses);
#if ESP8266_ENABLE_NETWORK
    assert(actual->network.rx_payload_bytes == expected->network.rx_payload_bytes);
    assert(actual->network.tx_payload_accepted_bytes == expected->network.tx_payload_accepted_bytes);
    assert(actual->network.rx_dropped_bytes == expected->network.rx_dropped_bytes);
    assert(actual->network.rx_dropped_datagrams == expected->network.rx_dropped_datagrams);
    assert(actual->network.connections_opened == expected->network.connections_opened);
    assert(actual->network.connections_closed == expected->network.connections_closed);
    assert(actual->network.wifi_disconnects == expected->network.wifi_disconnects);
    assert(actual->network.receive_overflows == expected->network.receive_overflows);
#endif
    assert(actual->recovery.attempts == expected->recovery.attempts);
    assert(actual->recovery.succeeded == expected->recovery.succeeded);
    assert(actual->recovery.failed == expected->recovery.failed);
    assert(actual->recovery.software_resets == expected->recovery.software_resets);
    assert(actual->recovery.hardware_resets == expected->recovery.hardware_resets);
    assert(actual->recovery.enable_resets == expected->recovery.enable_resets);
    assert(actual->recovery.power_cycles == expected->recovery.power_cycles);
    assert(actual->recovery.unexpected_restarts == expected->recovery.unexpected_restarts);
    assert(actual->saturated == expected->saturated);
}

/* Distinct member values expose omitted or transposed fields. */
static esp8266_statistics_t record(uint32_t base, bool saturated)
{
    esp8266_statistics_t stats = {0};
    stats.uart.rx_bytes = base ^ 0u;
    stats.uart.tx_accepted_bytes = base ^ 1u;
    stats.uart.rx_calls = base ^ 2u;
    stats.uart.tx_calls = base ^ 3u;
    stats.uart.rx_overruns = base ^ 4u;
    stats.uart.rx_errors = base ^ 5u;
    stats.uart.tx_errors = base ^ 6u;
    stats.uart.tx_busy_count = base ^ 7u;
    stats.transaction.accepted = base ^ 8u;
    stats.transaction.completed = base ^ 9u;
    stats.transaction.succeeded = base ^ 10u;
    stats.transaction.failed = base ^ 11u;
    stats.transaction.timeouts = base ^ 12u;
    stats.transaction.canceled = base ^ 13u;
    stats.transaction.unknown_outcomes = base ^ 14u;
    stats.transaction.busy_rejections = base ^ 15u;
    stats.transaction.firmware_errors = base ^ 16u;
    stats.transaction.max_duration_ms = base ^ 17u;
    stats.parser.lines_processed = base ^ 18u;
    stats.parser.frames_processed = base ^ 19u;
    stats.parser.malformed_headers = base ^ 20u;
    stats.parser.invalid_lengths = base ^ 21u;
    stats.parser.line_overflows = base ^ 22u;
    stats.parser.discarded_bytes = base ^ 23u;
    stats.parser.unknown_messages = base ^ 24u;
    stats.parser.synchronization_losses = base ^ 25u;
#if ESP8266_ENABLE_NETWORK
    stats.network.rx_payload_bytes = base ^ 26u;
    stats.network.tx_payload_accepted_bytes = base ^ 27u;
    stats.network.rx_dropped_bytes = base ^ 28u;
    stats.network.rx_dropped_datagrams = base ^ 29u;
    stats.network.connections_opened = base ^ 30u;
    stats.network.connections_closed = base ^ 31u;
    stats.network.wifi_disconnects = base ^ 32u;
    stats.network.receive_overflows = base ^ 33u;
#endif
    stats.recovery.attempts = base ^ 34u;
    stats.recovery.succeeded = base ^ 35u;
    stats.recovery.failed = base ^ 36u;
    stats.recovery.software_resets = base ^ 37u;
    stats.recovery.hardware_resets = base ^ 38u;
    stats.recovery.enable_resets = base ^ 39u;
    stats.recovery.power_cycles = base ^ 40u;
    stats.recovery.unexpected_restarts = base ^ 41u;
    stats.saturated = saturated;
    return stats;
}

static void capture(const esp8266_handle_t *handle)
{
    unsigned char before[sizeof(*handle)];
    unsigned char source_before[sizeof(esp8266_statistics_t)];
    esp8266_statistics_t out;
    const unsigned prior_calls = calls;
    memcpy(before, handle, sizeof(before));
    memcpy(source_before, handle->config.statistics, sizeof(source_before));
    memset(&out, 0xA5, sizeof(out));
    assert(esp8266_get_statistics(handle, &out) == ESP8266_OK);
    assert_record(&out, handle->config.statistics);
    assert(memcmp(before, handle, sizeof(before)) == 0);
    assert(memcmp(source_before, handle->config.statistics, sizeof(source_before)) == 0);
    assert(calls == prior_calls);
}

static void reject(const esp8266_handle_t *handle, esp8266_status_t status)
{
    unsigned char before[sizeof(esp8266_handle_t)];
    esp8266_statistics_t out;
    unsigned char output_before[sizeof(out)];
    const unsigned prior_calls = calls;
    if (handle) {
        memcpy(before, handle, sizeof(before));
    }
    memset(&out, 0xA5, sizeof(out));
    memcpy(output_before, &out, sizeof(out));
    assert(esp8266_get_statistics(handle, &out) == status);
    assert(memcmp(output_before, &out, sizeof(out)) == 0);
    if (handle) {
        assert(memcmp(before, handle, sizeof(before)) == 0);
    }
    assert(calls == prior_calls);
}

static void test_lifecycle(void)
{
    esp8266_handle_t handle = {0};
    esp8266_statistics_t stats = record(UINT32_MAX, true);
    uint8_t memory[3][16];
    esp8266_config_t config = {
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {.line = {memory[0], 16u}, .command = {memory[1], 16u},
                      .rx_chunk = {memory[2], 16u}},
        .timeouts = {1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u},
        .attach_mode = ESP8266_ATTACH_CLEAN_SESSION
    };
    reject(NULL, ESP8266_ERROR_INVALID_ARG);
    reject(&handle, ESP8266_ERROR_NOT_INITIALIZED);
    handle.state = ESP8266_STATE_READY;
    reject(&handle, ESP8266_ERROR_INVALID_STATE);
    handle.state = ESP8266_STATE_UNINITIALIZED;
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    reject(&handle, ESP8266_ERROR_UNSUPPORTED);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    config.statistics = &stats;
    config.features = ESP8266_FEATURE_STATISTICS;
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    const esp8266_statistics_t zero = {0};
    assert_record(&stats, &zero);
    capture(&handle);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    reject(&handle, ESP8266_ERROR_NOT_INITIALIZED);
}

static void test_rejections(void)
{
    esp8266_statistics_t stats = record(UINT32_MAX, true);
    esp8266_handle_t handle = {0};
    handle.port = &port;
    handle.state = ESP8266_STATE_FAULT;
    handle.config.features = ESP8266_FEATURE_STATISTICS;
    reject(&handle, ESP8266_ERROR_INVALID_STATE);
    handle.config.statistics = &stats;
    unsigned char before[sizeof(handle)];
    unsigned char source_before[sizeof(stats)];
    memcpy(before, &handle, sizeof(before));
    memcpy(source_before, &stats, sizeof(stats));
    assert(esp8266_get_statistics(&handle, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_get_statistics(&handle, &stats) == ESP8266_ERROR_INVALID_ARG);
    assert(memcmp(before, &handle, sizeof(before)) == 0);
    assert(memcmp(source_before, &stats, sizeof(stats)) == 0);
    handle.config.features = 0u;
    reject(&handle, ESP8266_ERROR_UNSUPPORTED);
    assert(memcmp(source_before, &stats, sizeof(stats)) == 0);
}

static unsigned test_retention(void)
{
    esp8266_handle_t handle = {0};
    esp8266_statistics_t stats = {0};
    handle.port = &port;
    handle.config.features = ESP8266_FEATURE_STATISTICS;
    handle.config.statistics = &stats;
    handle.fault.valid = true;
    handle.fault.latched = true;
    handle.event_loss = true;
    handle.dropped_events = UINT32_MAX;
    unsigned cases = 0u;
    const uint32_t patterns[] = {0u, UINT32_MAX, 0xA5A50000u};
    for (unsigned state = ESP8266_STATE_UNSYNCHRONIZED;
         state <= ESP8266_STATE_FAULT; ++state) {
        handle.state = (esp8266_state_t)state;
        for (size_t i = 0u; i < sizeof(patterns) / sizeof(patterns[0]); ++i) {
            for (unsigned flag = 0u; flag < 2u; ++flag) {
                stats = record(patterns[i], flag != 0u);
                capture(&handle);
                capture(&handle);
                ++cases;
            }
        }
    }
    return cases;
}

int main(void)
{
    test_lifecycle();
    test_rejections();
    const unsigned cases = test_retention();
    assert(calls == 0u);
    printf("get_statistics: PASS (%u injected records, repeated reads, zero callbacks)\n",
           cases);
    return 0;
}

#else

int main(void)
{
    puts("get_statistics: feature excluded");
    return 0;
}

#endif
