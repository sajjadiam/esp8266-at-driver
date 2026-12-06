/**
 * @file test_start.c
 * @brief Admission-only tests for API 03; no probe/recovery execution is simulated.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp8266.h"

typedef struct {
    uint32_t now;
    unsigned int clock_calls;
    unsigned int io_calls;
#if ESP8266_ENABLE_LOGGING
    unsigned int log_calls;
    esp8266_log_record_t log;
#endif
} test_backend_t;

/* Record any unexpected RX callback. */
static esp8266_rx_result_t test_rx(void *context, uint8_t *destination, size_t capacity)
{
    (void)destination;
    (void)capacity;
    ++((test_backend_t *)context)->io_calls;
    return (esp8266_rx_result_t){0};
}

/* Record any unexpected TX callback. */
static esp8266_tx_result_t test_tx(void *context, const uint8_t *source, size_t length)
{
    (void)source;
    (void)length;
    ++((test_backend_t *)context)->io_calls;
    return (esp8266_tx_result_t){0};
}

/* Count the sole clock observation at acceptance. */
static uint32_t test_now(void *context)
{
    test_backend_t *backend = context;
    ++backend->clock_calls;
    return backend->now;
}

/* Record any unexpected GPIO change. */
static esp8266_io_status_t test_control(void *context, bool value)
{
    (void)value;
    ++((test_backend_t *)context)->io_calls;
    return ESP8266_IO_OK;
}

/* Record any unexpected TX quiescence query or abort. */
static esp8266_io_status_t test_idle(void *context)
{
    ++((test_backend_t *)context)->io_calls;
    return ESP8266_IO_OK;
}

#if ESP8266_ENABLE_LOGGING
/* Retain a diagnostic record for assertions, not a pointer. */
static void test_log(void *context, const esp8266_log_record_t *record)
{
    test_backend_t *backend = context;
    ++backend->log_calls;
    backend->log = *record;
}
#endif

/* Build a port supporting all physical reset methods. */
static esp8266_port_t test_port(test_backend_t *backend)
{
    return (esp8266_port_t){
        .context = backend,
        .required = {test_rx, test_tx, test_now},
        .optional = {
            .set_reset_asserted = test_control, .set_enabled = test_control,
            .set_powered = test_control, .query_tx_idle = test_idle,
            .request_abort = test_idle, .retire_rx = test_idle,
            .qualify_boot = test_idle
        },
        .timing = {1u, 1u, 1u, 1u},
        .capabilities = ESP8266_HW_RESET | ESP8266_HW_ENABLE | ESP8266_HW_POWER |
                        ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_ABORT | ESP8266_HW_RX_RETIREMENT |
                        ESP8266_HW_BOOT_QUALIFICATION
    };
}

/* A minimal valid instance with no optional software features. */
static esp8266_config_t test_config(uint8_t memory[3][32])
{
    return (esp8266_config_t){
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {
            .line = {memory[0], 32u}, .command = {memory[1], 32u},
            .rx_chunk = {memory[2], 32u}
        },
        .timeouts = {1u, 2u, 1u, 1u, 3u, 10u, 1u, 8u},
        .attach_mode = ESP8266_ATTACH_CLEAN_SESSION
    };
}

#define TEST_HAS_PROFILE (ESP8266_ENABLE_PROFILE_ESP_AT_2_3 || \
    ESP8266_ENABLE_PROFILE_ESP_AT_2_2 || ESP8266_ENABLE_PROFILE_NONOS_AT)

/* Check rejected requests preserve even object representation and use no callbacks. */
static void test_reject(esp8266_handle_t *handle, test_backend_t *backend,
                        esp8266_status_t expected)
{
    unsigned char before[sizeof(*handle)];
    memcpy(before, handle, sizeof(*handle));
    const unsigned int clock_calls = backend->clock_calls;
    const unsigned int io_calls = backend->io_calls;
#if ESP8266_ENABLE_LOGGING
    const unsigned int log_calls = backend->log_calls;
#endif
    assert(esp8266_start(handle) == expected);
    assert(memcmp(before, handle, sizeof(*handle)) == 0);
    assert(backend->clock_calls == clock_calls && backend->io_calls == io_calls);
#if ESP8266_ENABLE_LOGGING
    assert(backend->log_calls == log_calls);
#endif
}

/* Bootstrap validation includes table extents, exact stems and capacity. */
static void test_bootstrap(void)
{
    uint8_t memory[3][32];
    memset(memory, 0xA5, sizeof(memory));
    test_backend_t backend = {0};
    const esp8266_port_t port = test_port(&backend);
    const char *const good[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"};
    const char *const bad[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+RST"};
    const char *const short_stem[] = {[ESP8266_CMD_AT] = "A", [ESP8266_CMD_GMR] = "AT+GMR"};
    const char *const suffix[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR\r\n"};
    const char *const missing[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = NULL};
    const esp8266_command_table_t tables[] = {
        {NULL, 0u}, {good, 3u}, {bad, 3u}, {good, 1u}, {short_stem, 3u},
        {suffix, 3u}, {missing, 3u}
    };
    for (size_t i = 0u; i < sizeof(tables) / sizeof(tables[0]); ++i) {
        for (size_t capacity = 4u; capacity <= 9u; ++capacity) {
            esp8266_handle_t handle = {0};
            esp8266_config_t config = test_config(memory);
            config.command_table = tables[i];
            config.workspace.command.capacity = capacity;
            assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
            esp8266_status_t expected = ESP8266_PENDING;
            if (!TEST_HAS_PROFILE) {
                expected = ESP8266_ERROR_UNSUPPORTED;
            } else if (capacity < 8u) {
                expected = ESP8266_ERROR_BUFFER_OVERFLOW;
            } else if (i == 0u && !ESP8266_ENABLE_DEFAULT_COMMAND_TABLE) {
                expected = ESP8266_ERROR_UNSUPPORTED;
            } else if (i > 1u) {
                expected = ESP8266_ERROR_INVALID_CONFIG;
            }
            if (expected != ESP8266_PENDING) {
                test_reject(&handle, &backend, expected);
            } else {
                const unsigned int calls = backend.clock_calls;
                assert(esp8266_start(&handle) == ESP8266_PENDING);
                assert(backend.clock_calls == calls + 1u);
                assert(handle.start_phase == ESP8266_START_QUEUED);
                assert(handle.state == ESP8266_STATE_PROBING && !handle.synchronized);
                assert(handle.session_id == 0u && handle.terminal.state == ESP8266_MAILBOX_EMPTY);
                assert(handle.transaction.state == ESP8266_TRANSACTION_IDLE);
                assert(!handle.tx_quiescence_required && handle.profile == NULL);
                test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
                assert(esp8266_deinit(&handle) == ESP8266_ERROR_BUSY);
            }
            /* Test-only fixture ends here; no production forced detach. */
        }
    }
    for (size_t i = 0; i < sizeof(memory); ++i) {
        assert(((const unsigned char *)memory)[i] == 0xA5u);
    }
    assert(backend.io_calls == 0u);
}

/* Reject reused assertion and all inconsistent admission states. */
static void test_lifecycle(void)
{
    uint8_t memory[3][32] = {{0}};
    test_backend_t backend = {0};
    const esp8266_port_t port = test_port(&backend);
    esp8266_config_t config = test_config(memory);
    esp8266_handle_t handle = {0};
    assert(esp8266_start(NULL) == ESP8266_ERROR_INVALID_ARG);
    test_reject(&handle, &backend, ESP8266_ERROR_NOT_INITIALIZED);
    config.attach_mode = ESP8266_ATTACH_NONE;
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_CONFIG);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    config.attach_mode = ESP8266_ATTACH_CLEAN_SESSION;
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    const esp8266_handle_t pristine = handle; /* Synthetic fixtures only. */
    handle.port = NULL;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle = pristine;
    handle.state = ESP8266_STATE_READY;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle.state = ESP8266_STATE_FAULT;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle.state = ESP8266_STATE_RECOVERING;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.transaction.state = ESP8266_TRANSACTION_COMMAND_TX;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.recovery.deadline_valid = true;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.start_phase = ESP8266_START_FINISHED;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle = pristine;
    handle.session_id = 1u;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle = pristine;
    handle.tx_quiescence_required = true;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle = pristine;
    handle.fault.latched = true;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle = pristine;
    handle.synchronized = true;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    assert(backend.clock_calls == 0u && backend.io_calls == 0u);
}

#if TEST_HAS_PROFILE
/* Controlled reset skips software reset; both paths arm wrap-safe deadlines. */
static void test_attach(void)
{
    uint8_t memory[3][32] = {{0}};
    const char *const stems[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"};
    const esp8266_recovery_method_t methods[] = {
        ESP8266_RECOVERY_SOFTWARE, ESP8266_RECOVERY_ENABLE, ESP8266_RECOVERY_RESET
    };
    for (unsigned int reset = 0u; reset < 2u; ++reset) {
        test_backend_t backend = {.now = UINT32_MAX - 3u};
        esp8266_port_t port = test_port(&backend);
        esp8266_config_t config = test_config(memory);
        config.command_table = (esp8266_command_table_t){stems, 3u};
        config.attach_mode = reset ? ESP8266_ATTACH_CONTROLLED_RESET : ESP8266_ATTACH_CLEAN_SESSION;
        if (reset) {
            config.recovery.methods = methods;
            config.recovery.method_count = 3u;
            config.recovery.max_attempts = 2u;
        } else {
            port.optional = (esp8266_optional_ops_t){0};
            port.capabilities = 0u;
        }
        esp8266_handle_t handle = {0};
        assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
        assert(esp8266_start(&handle) == ESP8266_PENDING);
        assert(handle.state == (reset ? ESP8266_STATE_RECOVERING : ESP8266_STATE_PROBING));
        assert(handle.start_deadline_ms == (reset ? 6u : 4u));
        assert(handle.recovery.method_index == (reset ? 1u : 0u));
        assert(handle.recovery.attempt == 0u && !handle.recovery.deadline_valid);
        assert(handle.parser.state == (reset ? ESP8266_PARSER_LOST : ESP8266_PARSER_TEXT));
        assert(handle.start_phase == ESP8266_START_QUEUED);
        assert(handle.session_id == 0u && !handle.synchronized);
        assert(handle.next_transaction_id == 1u);
        assert(handle.firmware_caps.known == 0u && handle.firmware_caps.supported == 0u);
        assert(backend.clock_calls == 1u && backend.io_calls == 0u);
        assert(esp8266_deinit(&handle) == ESP8266_ERROR_BUSY);
    }
}
#endif

#if TEST_HAS_PROFILE && (ESP8266_ENABLE_EVENT_QUEUE || ESP8266_ENABLE_LOGGING)
/* Optional diagnostics cannot delay or veto admission; queue loss saturates. */
static void test_notification(void)
{
    uint8_t memory[3][32] = {{0}};
    const char *const stems[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"};
    for (unsigned int mode = 0u; mode < 4u; ++mode) {
        test_backend_t backend = {.now = 31u};
        const esp8266_port_t port = test_port(&backend);
        esp8266_config_t config = test_config(memory);
        config.command_table = (esp8266_command_table_t){stems, 3u};
#if ESP8266_ENABLE_EVENT_QUEUE
        esp8266_event_t events[1] = {{.type = ESP8266_EVENT_ERROR}};
        if (mode != 0u) {
            config.features |= ESP8266_FEATURE_EVENT_QUEUE;
            config.event_storage = (esp8266_event_storage_t){events, 1u};
        }
#endif
#if ESP8266_ENABLE_LOGGING
        if (mode != 0u) {
            config.features |= ESP8266_FEATURE_LOGGING;
            config.logging = (esp8266_log_config_t){
                .callback = test_log, .user_context = &backend,
                .level = mode == 1u ? ESP8266_LOG_INFO : ESP8266_LOG_ERROR
            };
        }
#endif
        esp8266_handle_t handle = {0};
        assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
#if ESP8266_ENABLE_EVENT_QUEUE
        if (mode >= 2u) {
            handle.event_queue.count = 1u;
            handle.dropped_events = mode == 3u ? UINT32_MAX : 0u;
        }
#endif
        assert(esp8266_start(&handle) == ESP8266_PENDING);
#if ESP8266_ENABLE_EVENT_QUEUE
        if (mode == 1u) {
            assert(handle.event_queue.count == 1u && handle.event_queue.head == 0u);
            assert(events[0].type == ESP8266_EVENT_STATE_CHANGED && events[0].timestamp_ms == 31u);
            assert(events[0].data.state.previous == ESP8266_STATE_UNSYNCHRONIZED);
            assert(events[0].data.state.current == ESP8266_STATE_PROBING);
            assert(!handle.event_loss);
        } else {
            assert(events[0].type == ESP8266_EVENT_ERROR);
            assert(handle.event_loss == (mode >= 2u));
            assert(handle.dropped_events == (mode == 3u ? UINT32_MAX : mode == 2u ? 1u : 0u));
        }
#endif
#if ESP8266_ENABLE_LOGGING
        assert(backend.log_calls == (mode == 1u ? 1u : 0u));
        if (mode == 1u) {
            assert(backend.log.code == ESP8266_LOG_CODE_STATE_CHANGED);
            assert(backend.log.timestamp_ms == 31u && backend.log.status == ESP8266_PENDING);
            assert(backend.log.value == (uint32_t)ESP8266_STATE_PROBING);
        }
#endif
        assert(backend.clock_calls == 1u && backend.io_calls == 0u);
    }
}
#endif

#if ESP8266_ENABLE_CUSTOM_PROFILE && ESP8266_ENABLE_PROFILE_ESP_AT_2_3
/* Custom family cannot implicitly inherit the standard bootstrap source. */
static void test_custom_profile(void)
{
    uint8_t memory[3][32] = {{0}};
    const uint8_t identity[] = {0x41u};
    const char *const stems[] = {[ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"};
    const esp8266_profile_t profile = {
        .identity = {identity, sizeof(identity)},
        .family = ESP8266_FIRMWARE_CUSTOM,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    const esp8266_profile_t *const registry[] = {&profile};
    test_backend_t backend = {0};
    const esp8266_port_t port = test_port(&backend);
    esp8266_config_t config = test_config(memory);
    config.profile = ESP8266_PROFILE_CUSTOM;
    config.profile_registry = (esp8266_profile_registry_t){registry, 1u};
    esp8266_handle_t handle = {0};
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    test_reject(&handle, &backend, ESP8266_ERROR_UNSUPPORTED);
    assert(esp8266_deinit(&handle) == ESP8266_OK);
    config.command_table = (esp8266_command_table_t){stems, 3u};
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    assert(esp8266_start(&handle) == ESP8266_PENDING);
    assert(handle.profile == NULL && handle.session_id == 0u);
    assert(backend.clock_calls == 1u && backend.io_calls == 0u);
}
#endif

int main(void)
{
    test_bootstrap();
    test_lifecycle();
#if TEST_HAS_PROFILE
    test_attach();
#endif
#if TEST_HAS_PROFILE && (ESP8266_ENABLE_EVENT_QUEUE || ESP8266_ENABLE_LOGGING)
    test_notification();
#endif
#if ESP8266_ENABLE_CUSTOM_PROFILE && ESP8266_ENABLE_PROFILE_ESP_AT_2_3
    test_custom_profile();
#endif
    puts("PASS: start admission, bootstrap matrix, lifecycle, eligible attach/diagnostic paths");
    return 0;
}
