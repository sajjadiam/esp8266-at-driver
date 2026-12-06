/**
 * @file test_get_fault.c
 * @brief Retained root fault read tests; injected records are not firmware evidence.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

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
    return UINT32_MAX;
}

static const esp8266_port_t port = {.required = {rx, tx, clock_now}};

/* Compare semantic fields rather than padding in two different objects. */
static void assert_record(
    const esp8266_fault_info_t *actual,
    const esp8266_fault_info_t *expected
)
{
    assert(actual->timestamp_ms == expected->timestamp_ms);
    assert(actual->session_id == expected->session_id);
    assert(actual->transaction_id == expected->transaction_id);
    assert(actual->uart_faults == expected->uart_faults);
    assert(actual->firmware_error_code == expected->firmware_error_code);
    assert(actual->status == expected->status);
    assert(actual->source == expected->source);
    assert(actual->driver_state == expected->driver_state);
    assert(actual->transaction_state == expected->transaction_state);
    assert(actual->valid == expected->valid);
    assert(actual->latched == expected->latched);
    assert(actual->firmware_error_valid == expected->firmware_error_valid);
}

/* All successful reads must preserve the entire handle, including its padding. */
static esp8266_fault_info_t capture(const esp8266_handle_t *handle)
{
    unsigned char before[sizeof(*handle)];
    esp8266_fault_info_t fault;
    const unsigned prior_calls = calls;

    memcpy(before, handle, sizeof(before));
    memset(&fault, 0xA5, sizeof(fault));
    assert(esp8266_get_fault(handle, &fault) == ESP8266_OK);
    assert_record(&fault, &handle->fault);
    assert(memcmp(before, handle, sizeof(before)) == 0);
    assert(calls == prior_calls);
    return fault;
}

/* Rejection preserves output and handle object representations. */
static void reject(const esp8266_handle_t *handle, esp8266_status_t status)
{
    unsigned char before[sizeof(esp8266_handle_t)];
    esp8266_fault_info_t fault;
    unsigned char output_before[sizeof(fault)];
    const unsigned prior_calls = calls;

    if (handle) {
        memcpy(before, handle, sizeof(before));
    }
    memset(&fault, 0xA5, sizeof(fault));
    memcpy(output_before, &fault, sizeof(fault));
    assert(esp8266_get_fault(handle, &fault) == status);
    assert(memcmp(output_before, &fault, sizeof(fault)) == 0);
    if (handle) {
        assert(memcmp(before, handle, sizeof(before)) == 0);
    }
    assert(calls == prior_calls);
}

static void test_lifecycle(void)
{
    esp8266_handle_t handle = {0};
    uint8_t memory[3][16];
    const esp8266_config_t config = {
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {.line = {memory[0], 16u}, .command = {memory[1], 16u},
                      .rx_chunk = {memory[2], 16u}},
        .timeouts = {1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u},
        .attach_mode = ESP8266_ATTACH_CLEAN_SESSION
    };
    unsigned char before[sizeof(handle)];

    reject(NULL, ESP8266_ERROR_INVALID_ARG);
    reject(&handle, ESP8266_ERROR_NOT_INITIALIZED);
    handle.state = ESP8266_STATE_READY;
    reject(&handle, ESP8266_ERROR_INVALID_STATE);
    handle.state = ESP8266_STATE_UNINITIALIZED;
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    const esp8266_fault_info_t initial = capture(&handle);
    const esp8266_fault_info_t empty = {0};
    assert_record(&initial, &empty);
    memcpy(before, &handle, sizeof(before));
    assert(esp8266_get_fault(&handle, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_get_fault(&handle, &handle.fault) == ESP8266_ERROR_INVALID_ARG);
    assert(memcmp(before, &handle, sizeof(before)) == 0);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    reject(&handle, ESP8266_ERROR_NOT_INITIALIZED);
}

/* Preserve observation metadata even when the current session/state differs. */
static void test_observation(
    esp8266_handle_t *handle,
    esp8266_error_source_t source,
    unsigned flags
)
{
    handle->fault = (esp8266_fault_info_t){
        .timestamp_ms = flags & 4u ? 0u : UINT32_MAX,
        .session_id = 7u,
        .transaction_id = UINT32_MAX,
        .uart_faults = ESP8266_RX_OVERRUN | ESP8266_RX_LOSS,
        .firmware_error_code = flags & 4u ? 0u : UINT32_MAX,
        .status = ESP8266_ERROR_SYNC_LOST,
        .source = source,
        .driver_state = ESP8266_STATE_READY,
        .transaction_state = ESP8266_TRANSACTION_WAIT_RESPONSE,
        .valid = (flags & 1u) != 0u,
        .latched = (flags & 2u) != 0u,
        .firmware_error_valid = (flags & 4u) != 0u
    };
    const esp8266_fault_info_t first = capture(handle);
    const esp8266_fault_info_t second = capture(handle);
    esp8266_snapshot_t snapshot;

    assert_record(&first, &second);
    assert(esp8266_get_snapshot(handle, &snapshot) == ESP8266_OK);
    assert_record(&snapshot.fault, &first);
    assert(snapshot.last_error == ESP8266_ERROR_TIMEOUT);
    assert(snapshot.session_id == 8u);
}

static unsigned test_retention(void)
{
    esp8266_handle_t handle = {0};
    handle.port = &port;
    handle.session_id = 8u;
    handle.last_error = ESP8266_ERROR_TIMEOUT;
    handle.tx_quiescence_required = true;
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
    unsigned cases = 0u;

    for (unsigned state = ESP8266_STATE_UNSYNCHRONIZED;
         state <= ESP8266_STATE_FAULT; ++state) {
        handle.state = (esp8266_state_t)state;
        for (unsigned source = ESP8266_ERROR_SOURCE_NONE;
             source <= ESP8266_ERROR_SOURCE_APPLICATION; ++source) {
            for (unsigned flags = 0u; flags < 8u; ++flags) {
                test_observation(&handle, (esp8266_error_source_t)source, flags);
                ++cases;
            }
        }
    }
    return cases;
}

int main(void)
{
    test_lifecycle();
    const unsigned cases = test_retention();
    assert(calls == 0u);
    printf("get_fault: PASS (%u injected records, repeated reads, zero callbacks)\n", cases);
    return 0;
}
