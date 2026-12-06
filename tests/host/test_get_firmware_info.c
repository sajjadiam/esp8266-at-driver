/**
 * @file test_get_firmware_info.c
 * @brief Retained firmware identity tests; injected records are not probe evidence.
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

/* Compare semantic fields without depending on structure padding. */
static void assert_version(const esp8266_version_t *actual, const esp8266_version_t *expected)
{
    assert(actual->major == expected->major);
    assert(actual->minor == expected->minor);
    assert(actual->patch == expected->patch);
    assert(actual->revision == expected->revision);
}

static void assert_record(
    const esp8266_firmware_info_t *actual,
    const esp8266_firmware_info_t *expected
)
{
    assert_version(&actual->at_version, &expected->at_version);
    assert_version(&actual->sdk_version, &expected->sdk_version);
    assert_version(&actual->binary_version, &expected->binary_version);
    assert(actual->family == expected->family);
    assert(actual->at_version_valid == expected->at_version_valid);
    assert(actual->sdk_version_valid == expected->sdk_version_valid);
    assert(actual->binary_version_valid == expected->binary_version_valid);
}

/* Successful extraction must not modify the source or call the backend. */
static esp8266_firmware_info_t capture(const esp8266_handle_t *handle)
{
    unsigned char before[sizeof(*handle)];
    esp8266_firmware_info_t info;
    const unsigned prior_calls = calls;

    memcpy(before, handle, sizeof(before));
    memset(&info, 0xA5, sizeof(info));
    assert(esp8266_get_firmware_info(handle, &info) == ESP8266_OK);
    assert_record(&info, &handle->firmware);
    assert(memcmp(before, handle, sizeof(before)) == 0);
    assert(calls == prior_calls);
    return info;
}

/* Rejection preserves output and handle object representations. */
static void reject(const esp8266_handle_t *handle, esp8266_status_t status)
{
    unsigned char before[sizeof(esp8266_handle_t)];
    esp8266_firmware_info_t info;
    unsigned char output_before[sizeof(info)];
    const unsigned prior_calls = calls;

    if (handle) {
        memcpy(before, handle, sizeof(before));
    }
    memset(&info, 0xA5, sizeof(info));
    memcpy(output_before, &info, sizeof(info));
    assert(esp8266_get_firmware_info(handle, &info) == status);
    assert(memcmp(output_before, &info, sizeof(info)) == 0);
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
    const esp8266_firmware_info_t initial = capture(&handle);
    const esp8266_firmware_info_t unknown = {0};
    assert_record(&initial, &unknown);
    memcpy(before, &handle, sizeof(before));
    assert(esp8266_get_firmware_info(&handle, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_get_firmware_info(&handle, &handle.firmware) == ESP8266_ERROR_INVALID_ARG);
    assert(memcmp(before, &handle, sizeof(before)) == 0);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    reject(&handle, ESP8266_ERROR_NOT_INITIALIZED);
}

/* The numeric values are arbitrary injected patterns, not documented release versions. */
static const esp8266_version_t patterns[] = {
    {0u, 0u, 0u, 0u},
    {UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX},
    {1u, 256u, 32768u, 65534u}
};

/* Validity flags, observed family and numeric values are copied independently. */
static void test_record(esp8266_handle_t *handle, unsigned family, unsigned flags, size_t pattern)
{
    handle->firmware = (esp8266_firmware_info_t){
        .at_version = patterns[pattern],
        .sdk_version = patterns[(pattern + 1u) % 3u],
        .binary_version = patterns[(pattern + 2u) % 3u],
        .family = (esp8266_firmware_family_t)family,
        .at_version_valid = (flags & 1u) != 0u,
        .sdk_version_valid = (flags & 2u) != 0u,
        .binary_version_valid = (flags & 4u) != 0u
    };
    const esp8266_firmware_info_t first = capture(handle);
    const esp8266_firmware_info_t second = capture(handle);
    assert_record(&first, &second);
}

static unsigned test_retention(void)
{
    esp8266_handle_t handle = {0};
    handle.port = &port;
    handle.config.profile = ESP8266_PROFILE_ESP_AT;
    handle.session_id = 8u;
    handle.last_error = ESP8266_ERROR_TIMEOUT;
    handle.tx_quiescence_required = true;
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
    unsigned cases = 0u;

    for (unsigned state = ESP8266_STATE_UNSYNCHRONIZED;
         state <= ESP8266_STATE_FAULT; ++state) {
        handle.state = (esp8266_state_t)state;
        handle.synchronized = state == ESP8266_STATE_READY;
        for (unsigned family = ESP8266_FIRMWARE_UNKNOWN;
             family <= ESP8266_FIRMWARE_CUSTOM; ++family) {
            for (unsigned flags = 0u; flags < 8u; ++flags) {
                for (size_t pattern = 0u; pattern < 3u; ++pattern) {
                    test_record(&handle, family, flags, pattern);
                    ++cases;
                }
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
    printf("get_firmware_info: PASS (%u injected records, repeated reads, zero callbacks)\n",
           cases);
    return 0;
}
