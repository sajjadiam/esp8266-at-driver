/**
 * @file test_recover.c
 * @brief Admission-only tests for API 04; no probe/recovery execution is simulated.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp8266_recovery.h"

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
            .qualify_boot = test_idle, .prepare_software_reset = test_idle
        },
        .timing = {1u, 1u, 1u, 1u},
        .capabilities = ESP8266_HW_RESET | ESP8266_HW_ENABLE | ESP8266_HW_POWER |
                        ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_ABORT | ESP8266_HW_RX_RETIREMENT |
                        ESP8266_HW_BOOT_QUALIFICATION | ESP8266_HW_SOFTWARE_RESET_EPOCH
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
    assert(esp8266_recover(handle) == expected);
    assert(memcmp(before, handle, sizeof(*handle)) == 0);
    assert(backend->clock_calls == clock_calls && backend->io_calls == io_calls);
#if ESP8266_ENABLE_LOGGING
    assert(backend->log_calls == log_calls);
#endif
}

static const char *const stems[] = {
    [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR", [ESP8266_CMD_RST] = "AT+RST"
};
static const esp8266_recovery_method_t methods[] = {
    ESP8266_RECOVERY_SOFTWARE, ESP8266_RECOVERY_RESET,
    ESP8266_RECOVERY_ENABLE, ESP8266_RECOVERY_POWER_CYCLE
};

/* Build a configuration with an explicit bootstrap and ordered methods. */
static esp8266_config_t recovery_config(uint8_t memory[3][32])
{
    esp8266_config_t config = test_config(memory);
    config.command_table = (esp8266_command_table_t){stems, sizeof(stems) / sizeof(stems[0])};
    config.recovery.methods = methods;
    config.recovery.method_count = sizeof(methods) / sizeof(methods[0]) -
        (ESP8266_ENABLE_POWER_CYCLE ? 0u : 1u);
    config.recovery.max_attempts = 2u;
    config.recovery.backoff_ms = 1u;
    return config;
}

/* Reject busy or invalid instances without touching any callback or field. */
static void test_lifecycle(void)
{
    uint8_t memory[3][32] = {{0}};
    test_backend_t backend = {0};
    const esp8266_port_t port = test_port(&backend);
    esp8266_config_t config = recovery_config(memory);
    esp8266_handle_t handle = {0};
    assert(esp8266_recover(NULL) == ESP8266_ERROR_INVALID_ARG);
    test_reject(&handle, &backend, ESP8266_ERROR_NOT_INITIALIZED);
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    const esp8266_handle_t pristine = handle; /* Synthetic fixture only. */
    handle.port = NULL;
    test_reject(&handle, &backend, ESP8266_ERROR_INVALID_STATE);
    handle = pristine;
    handle.state = ESP8266_STATE_PROBING;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle.state = ESP8266_STATE_RECOVERING;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.transaction.state = ESP8266_TRANSACTION_COMMAND_TX;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle.terminal.state = ESP8266_MAILBOX_RESERVED;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.recovery.deadline_valid = true;
    test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
    handle = pristine;
    handle.session_id = UINT32_MAX;
    test_reject(&handle, &backend, ESP8266_ERROR_ID_EXHAUSTED);
    handle = pristine;
    handle.config.recovery.method_count = 0u;
    test_reject(&handle, &backend, ESP8266_ERROR_UNSUPPORTED);
    handle = pristine;
    handle.config.workspace.command.capacity = 7u;
    test_reject(&handle, &backend, TEST_HAS_PROFILE ? ESP8266_ERROR_BUFFER_OVERFLOW :
                ESP8266_ERROR_UNSUPPORTED);
    handle = pristine;
    handle.config.command_table.count = 1u;
    test_reject(&handle, &backend, TEST_HAS_PROFILE ? ESP8266_ERROR_INVALID_CONFIG :
                ESP8266_ERROR_UNSUPPORTED);
}

/* Fault containment must retain actuator ownership evidence and first causal fault. */
static void test_physical_fault_admission(void)
{
    const esp8266_physical_phase_t phases[] = {
        ESP8266_PHYSICAL_IDLE, ESP8266_PHYSICAL_ARM_HOLD,
        ESP8266_PHYSICAL_HOLD, ESP8266_PHYSICAL_RETIRE_RX,
        ESP8266_PHYSICAL_RELEASE, ESP8266_PHYSICAL_ARM_SETTLE,
        ESP8266_PHYSICAL_SETTLE, ESP8266_PHYSICAL_DONE,
        ESP8266_PHYSICAL_CONTROL_UNKNOWN
    };
    const esp8266_fault_observation_t root = {
        ESP8266_RX_OVERRUN, ESP8266_ERROR_DATA_LOSS, ESP8266_ERROR_SOURCE_UART
    };
    const esp8266_fault_observation_t failure = {
        0u, ESP8266_ERROR_PORT, ESP8266_ERROR_SOURCE_RECOVERY
    };
    for (size_t p = 0u; p < sizeof(phases) / sizeof(phases[0]); ++p) {
        for (unsigned int owner = 0u; owner < 2u; ++owner) {
            uint8_t memory[3][32] = {{0}};
            test_backend_t backend = {.now = 31u};
            const esp8266_port_t port = test_port(&backend);
            const esp8266_config_t config = recovery_config(memory);
            esp8266_handle_t h = {0};
            assert(esp8266_init(&h, &config, &port) == ESP8266_OK);
            h.session_id = 7u;
            assert(esp8266_fault_latch(&h, &root, 10u) == ESP8266_OK);

            /* Synthetic admitted recovery, independent of compiled profile options. */
            h.state = ESP8266_STATE_RECOVERING;
            h.start_phase = owner ? ESP8266_START_ACTIVE : ESP8266_START_FINISHED;
            h.start_deadline_ms = 50u;
            h.recovery.method_index = ESP8266_ENABLE_POWER_CYCLE ? 3u : 2u;
            h.recovery.deadline_valid = owner == 0u;
            h.recovery.deadline_ms = 50u;
            h.recovery.physical_phase = phases[p];
            h.recovery.physical_deadline_ms = 40u;
            assert(esp8266_fault_latch(&h, &failure, 20u) == ESP8266_OK);
            assert(h.state == ESP8266_STATE_FAULT && !h.synchronized);
            assert(h.session_id == 7u && h.fault.session_id == 7u);
            assert(h.fault.latched && h.fault.valid &&
                   h.fault.timestamp_ms == 10u && h.fault.status == ESP8266_ERROR_DATA_LOSS &&
                   h.fault.uart_faults == ESP8266_RX_OVERRUN);
            assert(h.last_error == ESP8266_ERROR_PORT);
            assert(h.recovery.physical_phase == phases[p] &&
                   h.recovery.physical_deadline_ms == 40u);
            assert(!h.recovery.deadline_valid && h.start_phase == ESP8266_START_FINISHED);
            assert(backend.clock_calls == 0u && backend.io_calls == 0u);

            const bool safe = phases[p] == ESP8266_PHYSICAL_IDLE ||
                phases[p] == ESP8266_PHYSICAL_ARM_SETTLE ||
                phases[p] == ESP8266_PHYSICAL_SETTLE ||
                phases[p] == ESP8266_PHYSICAL_DONE;
            if (!safe) {
                test_reject(&h, &backend, ESP8266_ERROR_INVALID_STATE);
                assert(esp8266_deinit(&h) == ESP8266_OK);
                assert(h.state == ESP8266_STATE_UNINITIALIZED);
                assert(backend.clock_calls == 0u && backend.io_calls == 0u);
            } else if (TEST_HAS_PROFILE) {
                assert(esp8266_recover(&h) == ESP8266_PENDING);
                assert(h.recovery.physical_phase == ESP8266_PHYSICAL_IDLE);
                assert(h.fault.latched && h.fault.timestamp_ms == 10u);
                assert(backend.clock_calls == 1u && backend.io_calls == 0u);
            } else {
                test_reject(&h, &backend, ESP8266_ERROR_UNSUPPORTED);
            }
        }
    }
    puts("PASS: 18 physical fault/admission cases; no actuator side effects");
}

/* The admission does not need optional GPIO when only software was configured. */
static void test_untrusted_software(void)
{
    uint8_t memory[3][32] = {{0}};
    test_backend_t backend = {0};
    esp8266_port_t port = test_port(&backend);
    port.optional = (esp8266_optional_ops_t){0};
    port.capabilities = 0u;
    esp8266_config_t config = recovery_config(memory);
    config.recovery.method_count = 1u;
    esp8266_handle_t handle = {0};
    assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
    test_reject(&handle, &backend, ESP8266_ERROR_UNSUPPORTED);
    handle.state = ESP8266_STATE_FAULT;
    handle.tx_quiescence_required = true;
    test_reject(&handle, &backend, ESP8266_ERROR_UNSUPPORTED);
}

#if TEST_HAS_PROFILE
/* All physical methods remain eligible independently of software synchronization. */
static void test_physical(void)
{
    uint8_t memory[3][32];
    const esp8266_state_t states[] = {
        ESP8266_STATE_UNSYNCHRONIZED, ESP8266_STATE_READY, ESP8266_STATE_FAULT
    };
    for (size_t method = 1u; method < (ESP8266_ENABLE_POWER_CYCLE ? 4u : 3u); ++method) {
        for (size_t state = 0u; state < 3u; ++state) {
            memset(memory, 0xA5, sizeof(memory));
            test_backend_t backend = {.now = UINT32_MAX - 3u};
            const esp8266_port_t port = test_port(&backend);
            esp8266_config_t config = recovery_config(memory);
            config.recovery.methods = &methods[method];
            config.recovery.method_count = 1u;
            esp8266_handle_t handle = {0};
            assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
            handle.state = states[state];
            handle.session_id = 17u;
            handle.tx_quiescence_required = true;
            handle.fault = (esp8266_fault_info_t){.valid = true, .latched = true,
                .status = ESP8266_ERROR_UART, .session_id = 17u};
            handle.last_error = ESP8266_ERROR_UART;
#if ESP8266_ENABLE_NETWORK
            handle.network.table_valid = true;
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
            handle.auto_recovery_due_valid = true;
#endif
            assert(esp8266_recover(&handle) == ESP8266_PENDING);
            assert(handle.state == ESP8266_STATE_RECOVERING && !handle.synchronized);
            assert(handle.recovery.method_index == 0u && handle.recovery.attempt == 0u);
            assert(handle.recovery.deadline_valid && handle.recovery.deadline_ms == 6u);
            assert(handle.start_phase == ESP8266_START_FINISHED);
            assert(handle.session_id == 17u && handle.next_transaction_id == 1u);
            assert(handle.fault.valid && handle.fault.latched &&
                   handle.last_error == ESP8266_ERROR_UART);
            assert(handle.fault.status == ESP8266_ERROR_UART && handle.fault.session_id == 17u);
            assert(handle.tx_quiescence_required && handle.parser.state == ESP8266_PARSER_LOST);
#if ESP8266_ENABLE_NETWORK
            assert(!handle.network.table_valid);
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
            assert(!handle.auto_recovery_due_valid);
#endif
            for (size_t i = 0u; i < 3u; ++i) {
                for (size_t j = 0u; j < 32u; ++j) {
                    assert(memory[i][j] == 0xA5u);
                }
            }
            assert(backend.clock_calls == 1u && backend.io_calls == 0u);
            test_reject(&handle, &backend, ESP8266_ERROR_BUSY);
            assert(esp8266_start(&handle) == ESP8266_ERROR_BUSY);
            assert(esp8266_deinit(&handle) == ESP8266_ERROR_BUSY);
        }
    }
}

/* A qualified synthetic READY profile is required for the software path. */
static void test_software(void)
{
    uint8_t memory[3][32] = {{0}};
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE;
    const esp8266_command_rule_t rules[ESP8266_CMD_RST + 1][ESP8266_AT_TYPE_COUNT] = {
        [ESP8266_CMD_RST][ESP8266_AT_EXECUTE] = {
            .supported = true, .effects = ESP8266_AT_EFFECT_RESET,
            .required_capabilities = ESP8266_FW_BASE_AT
        }
    };
    const esp8266_profile_t profile = {
        .commands = {stems, sizeof(stems) / sizeof(stems[0])},
        .rules = rules, .rule_count = ESP8266_CMD_RST + 1u,
        .limits = {.max_command_length = 256u}
    };
    const char *const bad[] = {
        [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR", [ESP8266_CMD_RST] = "AT+RESTORE"
    };
    for (unsigned int mode = 0u; mode < 14u; ++mode) {
        test_backend_t backend = {0};
        const esp8266_port_t port = test_port(&backend);
        const esp8266_config_t config = recovery_config(memory);
        esp8266_handle_t handle = {0};
        assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
        handle.state = ESP8266_STATE_READY;
        handle.synchronized = true;
        handle.session_id = 1u;
        handle.profile = &profile;
        handle.firmware_caps = (esp8266_firmware_caps_t){caps, caps};
        switch (mode) {
        case 0u: break;
        case 1u: handle.synchronized = false; break;
        case 2u: handle.state = ESP8266_STATE_FAULT; break;
        case 3u: handle.tx_quiescence_required = true; break;
        case 4u: handle.parser.state = ESP8266_PARSER_BINARY; break;
        case 5u: handle.parser.line_length = 1u; break;
        case 6u: handle.parser.chunk_length = 1u; break;
        case 7u: handle.parser.frame_remaining = 1u; break;
        case 8u: handle.parser.frame_deadline_valid = true; break;
        case 9u: handle.profile = NULL; break;
        case 10u: handle.firmware_caps.known = 0u; break;
        case 11u: handle.config.command_table = (esp8266_command_table_t){bad, 3u}; break;
        case 12u: handle.fault.latched = true; break;
        case 13u: handle.parser.cr_pending = true; break;
        default: assert(false); break;
        }
        assert(esp8266_recover(&handle) == ESP8266_PENDING);
        assert(handle.recovery.method_index == (mode == 0u ? 0u : 1u));
        assert(handle.parser.state == (mode == 0u ? ESP8266_PARSER_TEXT : ESP8266_PARSER_LOST));
        assert(!handle.synchronized && handle.session_id == 1u);
        assert(backend.clock_calls == 1u && backend.io_calls == 0u);
    }
}

/* UART-only recovery must have a qualified reset rule; no silent physical fallback. */
static void test_software_only(void)
{
    uint8_t memory[3][32] = {{0}};
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE;
    for (unsigned int mode = 0u; mode < 12u; ++mode) {
        test_backend_t backend = {0};
        esp8266_port_t port = test_port(&backend);
        port.optional = (esp8266_optional_ops_t){.query_tx_idle = test_idle,
            .qualify_boot = test_idle, .prepare_software_reset = test_idle};
        port.capabilities = ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_BOOT_QUALIFICATION |
            ESP8266_HW_SOFTWARE_RESET_EPOCH;
        esp8266_config_t config = recovery_config(memory);
        config.recovery.method_count = 1u;
        esp8266_handle_t handle = {0};
        assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
        esp8266_command_rule_t rules[ESP8266_CMD_RST + 1][ESP8266_AT_TYPE_COUNT] = {
            [ESP8266_CMD_RST][ESP8266_AT_EXECUTE] = {
                .supported = true, .effects = ESP8266_AT_EFFECT_RESET
            }
        };
        esp8266_command_rule_t *rule = &rules[ESP8266_CMD_RST][ESP8266_AT_EXECUTE];
        const esp8266_command_rule_t (*readonly_rules)[ESP8266_AT_TYPE_COUNT] =
            (const esp8266_command_rule_t (*)[ESP8266_AT_TYPE_COUNT])rules;
        esp8266_profile_t profile = {
            .commands = {stems, sizeof(stems) / sizeof(stems[0])},
            .rules = readonly_rules, .rule_count = ESP8266_CMD_RST + 1u,
            .limits = {.max_command_length = 8u}
        };
        handle.state = ESP8266_STATE_READY;
        handle.synchronized = true;
        handle.session_id = 1u;
        handle.profile = &profile;
        handle.firmware_caps = (esp8266_firmware_caps_t){caps, caps};
        switch (mode) {
        case 0u: break;
        case 1u: rule->supported = false; break;
        case 2u: rule->effects = ESP8266_AT_EFFECT_NONE; break;
        case 3u: rule->effects |= ESP8266_AT_EFFECT_PERSISTENT; break;
        case 4u: rule->completion = ESP8266_COMPLETION_PROMPT_SEND; break;
        case 5u: rule->syntax = ESP8266_AT_SYNTAX_CUSTOM; break;
        case 6u: handle.firmware_caps.supported = ESP8266_FW_BASE_AT; break;
        case 7u: profile.limits.max_command_length = 7u; break;
        case 8u: profile.rule_count = (size_t)ESP8266_CMD_RST; break;
        case 9u: port.capabilities &= ~ESP8266_HW_SOFTWARE_RESET_EPOCH; break;
        case 10u: port.capabilities &= ~ESP8266_HW_TX_QUIESCENCE; break;
        case 11u: port.capabilities &= ~ESP8266_HW_BOOT_QUALIFICATION; break;
        default: assert(false); break;
        }
        if (mode == 0u) {
            assert(esp8266_recover(&handle) == ESP8266_PENDING);
            assert(handle.recovery.method_index == 0u && !handle.synchronized);
            assert(backend.clock_calls == 1u && backend.io_calls == 0u);
        } else {
            test_reject(&handle, &backend, ESP8266_ERROR_UNSUPPORTED);
        }
    }
}

#if ESP8266_ENABLE_EVENT_QUEUE || ESP8266_ENABLE_LOGGING
/* Admission events report the actual previous state and preserve a full queue. */
static void test_notification(void)
{
    uint8_t memory[3][32] = {{0}};
    for (unsigned int full = 0u; full < 2u; ++full) {
        test_backend_t backend = {.now = 31u};
        const esp8266_port_t port = test_port(&backend);
        esp8266_config_t config = recovery_config(memory);
#if ESP8266_ENABLE_EVENT_QUEUE
        esp8266_event_t events[1] = {{.type = ESP8266_EVENT_ERROR}};
        config.features |= ESP8266_FEATURE_EVENT_QUEUE;
        config.event_storage = (esp8266_event_storage_t){events, 1u};
#endif
#if ESP8266_ENABLE_LOGGING
        config.features |= ESP8266_FEATURE_LOGGING;
        config.logging = (esp8266_log_config_t){
            .callback = test_log, .user_context = &backend, .level = ESP8266_LOG_INFO
        };
#endif
        esp8266_handle_t handle = {0};
        assert(esp8266_init(&handle, &config, &port) == ESP8266_OK);
        handle.state = ESP8266_STATE_FAULT;
#if ESP8266_ENABLE_EVENT_QUEUE
        handle.event_queue.count = full;
        handle.dropped_events = full ? UINT32_MAX : 0u;
#endif
        assert(esp8266_recover(&handle) == ESP8266_PENDING);
#if ESP8266_ENABLE_EVENT_QUEUE
        assert(handle.event_queue.count == 1u && handle.event_loss == (full != 0u));
        if (full) {
            assert(events[0].type == ESP8266_EVENT_ERROR && handle.dropped_events == UINT32_MAX);
        } else {
            assert(events[0].type == ESP8266_EVENT_STATE_CHANGED);
            assert(events[0].data.state.previous == ESP8266_STATE_FAULT);
            assert(events[0].data.state.current == ESP8266_STATE_RECOVERING);
            assert(events[0].timestamp_ms == 31u);
        }
#endif
#if ESP8266_ENABLE_LOGGING
        assert(backend.log_calls == 1u && backend.log.status == ESP8266_PENDING);
        assert(backend.log.code == ESP8266_LOG_CODE_STATE_CHANGED);
        assert(backend.log.value == (uint32_t)ESP8266_STATE_RECOVERING);
#endif
        assert(backend.clock_calls == 1u && backend.io_calls == 0u);
    }
}
#endif
#endif

int main(void)
{
    test_lifecycle();
    test_physical_fault_admission();
    test_untrusted_software();
#if TEST_HAS_PROFILE
    test_physical();
    test_software();
    test_software_only();
#if ESP8266_ENABLE_EVENT_QUEUE || ESP8266_ENABLE_LOGGING
    test_notification();
#endif
#endif
    puts("PASS API 04 recovery admission; no hardware execution");
    return 0;
}
