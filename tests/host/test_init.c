/**
 * @file test_init.c
 * @brief Host tests for API 01; no real UART hardware exercised.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp8266.h"

static unsigned int calls;
static unsigned int cases;

/* Any callback during initialization is a contract violation. */
static esp8266_rx_result_t test_rx(void *ctx, uint8_t *dst, size_t capacity)
{
    (void)ctx; (void)dst; (void)capacity;
    ++calls;
    return (esp8266_rx_result_t){0};
}

/* Trap an unexpected TX attempt. */
static esp8266_tx_result_t test_tx(void *ctx, const uint8_t *src, size_t length)
{
    (void)ctx; (void)src; (void)length;
    ++calls;
    return (esp8266_tx_result_t){0};
}

/* Count unexpected clock sampling. */
static uint32_t test_clock(void *ctx)
{
    (void)ctx;
    ++calls;
    return 0u;
}

/* Count unexpected GPIO calls. */
static esp8266_io_status_t test_control(void *ctx, bool value)
{
    (void)ctx; (void)value;
    ++calls;
    return ESP8266_IO_OK;
}

/* Count unexpected quiescence/abort calls. */
static esp8266_io_status_t test_operation(void *ctx)
{
    (void)ctx;
    ++calls;
    return ESP8266_IO_OK;
}

/* Count unexpected RX hint calls. */
static bool test_hint(void *ctx)
{
    (void)ctx;
    ++calls;
    return false;
}

#if ESP8266_ENABLE_UART_RECONFIGURATION
/* Count unexpected reconfiguration. */
static esp8266_io_status_t test_uart(void *ctx, const esp8266_uart_config_t *config)
{
    (void)ctx; (void)config;
    ++calls;
    return ESP8266_IO_OK;
}
#endif

/* Build a UART-only descriptor; optional callbacks may be present but not authorized. */
static esp8266_port_t test_port(void)
{
    return (esp8266_port_t){
        .required = {test_rx, test_tx, test_clock},
        .optional = {
            .set_enabled = test_control, .set_reset_asserted = test_control,
            .set_powered = test_control, .request_abort = test_operation,
            .query_tx_idle = test_operation, .has_rx_work = test_hint,
            .retire_rx = test_operation, .qualify_boot = test_operation,
            .prepare_software_reset = test_operation,
#if ESP8266_ENABLE_BOOT_MANAGEMENT
            .set_bootloader = test_control,
#endif
#if ESP8266_ENABLE_UART_RECONFIGURATION
            .configure_uart = test_uart,
#endif
        },
        .timing = {1u, 1u, 1u, 1u}
    };
}

/* Use three disjoint, caller-owned scratch buffers. */
static esp8266_config_t test_config(uint8_t (*memory)[32])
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

/* Check atomic rejection, including preservation of the entire handle representation. */
static void reject(const esp8266_config_t *config, const esp8266_port_t *port)
{
    esp8266_handle_t h = {0};
    unsigned char before[sizeof(h)];
    memcpy(before, &h, sizeof(h));
    assert(esp8266_init(&h, config, port) == ESP8266_ERROR_INVALID_CONFIG);
    assert(memcmp(before, &h, sizeof(h)) == 0);
    assert(calls == 0u);
    ++cases;
}

/* Verify bind-only semantics, copied config, borrowed descriptor, and distinct instances. */
static void test_lifecycle(void)
{
    uint8_t memory[3][32], other[3][32];
    memset(memory, 0xa5, sizeof(memory));
    esp8266_config_t c = test_config(memory), d = test_config(other);
    esp8266_port_t p = test_port(), q = test_port();
    esp8266_handle_t a = {0}, b = {0};
    assert(esp8266_init(NULL, &c, &p) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_init(&a, NULL, &p) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_init(&a, &c, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_init(&a, &c, &p) == ESP8266_OK);
    assert(esp8266_init(&b, &d, &q) == ESP8266_OK);
    assert(a.port == &p && b.port == &q && a.state == ESP8266_STATE_UNSYNCHRONIZED);
    assert(!a.synchronized && !a.profile && !a.firmware_caps.known && !a.session_id);
    assert(a.next_transaction_id == 1u && a.terminal.state == ESP8266_MAILBOX_EMPTY);
    assert(a.transaction.state == ESP8266_TRANSACTION_IDLE && !a.fault.valid);
    assert(a.config.workspace.line.data == memory[0]);
    c.uart.baud_rate = 9600u;
    assert(a.config.uart.baud_rate == 115200u);
    assert(esp8266_init(&a, &c, &p) == ESP8266_ERROR_INVALID_STATE);
    for (size_t i = 0u; i < 3u; ++i) {
        for (size_t j = 0u; j < 32u; ++j) {
            assert(memory[i][j] == 0xa5u);
        }
    }
    assert(calls == 0u);
    ++cases;
}

/* Exhaust hardware masks with optional build-dependent members. */
static void test_capabilities(void)
{
    uint8_t memory[3][32];
    const esp8266_config_t c = test_config(memory);
    for (uint32_t mask = 0u; mask <= ESP8266_HW_ALL; ++mask) {
        esp8266_port_t p = test_port();
        esp8266_handle_t h = {0};
        p.capabilities = mask;
        p.flow_available = (mask & ESP8266_HW_FLOW) ? ESP8266_FLOW_RTS_CTS : 0u;
        const bool valid = (ESP8266_ENABLE_BOOT_MANAGEMENT || !(mask & ESP8266_HW_BOOT)) &&
            (ESP8266_ENABLE_UART_RECONFIGURATION || !(mask & ESP8266_HW_RECONFIGURE));
        assert(esp8266_init(&h, &c, &p) ==
               (valid ? ESP8266_OK : ESP8266_ERROR_INVALID_CONFIG));
        assert(h.state == (valid ? ESP8266_STATE_UNSYNCHRONIZED : ESP8266_STATE_UNINITIALIZED));
        ++cases;
    }
    assert(calls == 0u);
}

/* Test malformed input descriptors and state-independent configuration checks. */
static void test_invalid(void)
{
    uint8_t memory[3][32];
    const esp8266_config_t c = test_config(memory);
    const esp8266_port_t p = test_port();
#define BAD_CONFIG(member, value) do { esp8266_config_t bad = c; bad.member = (value); \
        reject(&bad, &p); } while (0)
#define BAD_PORT(member, value) do { esp8266_port_t bad = p; bad.member = (value); \
        reject(&c, &bad); } while (0)
    BAD_CONFIG(uart.baud_rate, 0u); BAD_CONFIG(uart.data_bits, 6u);
    BAD_CONFIG(uart.parity, (esp8266_parity_t)99); BAD_CONFIG(uart.stop_bits, (esp8266_stop_t)99);
    BAD_CONFIG(uart.flow, ESP8266_FLOW_RTS); BAD_CONFIG(features, UINT32_C(0x80000000));
    BAD_CONFIG(features, ESP8266_FEATURE_WIFI_STA); BAD_CONFIG(features, ESP8266_FEATURE_RX_RING);
    assert(((ESP8266_SW_COMPILED & ESP8266_FEATURE_TCP_SERVER) != 0u) ==
        (ESP8266_ENABLE_TCP_SERVER != 0));
    BAD_CONFIG(features, ESP8266_FEATURE_TCP | ESP8266_FEATURE_TCP_SERVER);
    BAD_CONFIG(workspace.line.data, NULL); BAD_CONFIG(workspace.line.capacity, 0u);
    BAD_CONFIG(workspace.command.capacity, 3u); BAD_CONFIG(workspace.rx_chunk.capacity, 0u);
    BAD_CONFIG(workspace.rx_chunk.data, memory[0]); BAD_CONFIG(timeouts.tx_ms, 0u);
    BAD_CONFIG(timeouts.frame_ms, UINT32_C(0x80000000)); BAD_CONFIG(timeouts.overall_ms, 0u);
    BAD_CONFIG(command_table.count, 1u); BAD_CONFIG(profile_registry.count, 1u);
    BAD_CONFIG(profile, (esp8266_profile_selection_t)99);
    BAD_CONFIG(attach_mode, ESP8266_ATTACH_CONTROLLED_RESET);
    BAD_CONFIG(recovery.max_attempts, 1u); BAD_CONFIG(recovery.backoff_ms, UINT32_MAX);
    BAD_PORT(required.read_rx, NULL); BAD_PORT(required.write_tx, NULL);
    BAD_PORT(required.now_ms, NULL); BAD_PORT(capabilities, UINT32_C(0x80000000));
    BAD_PORT(flow_available, ESP8266_FLOW_CTS); BAD_PORT(capabilities, ESP8266_HW_FLOW);
    BAD_PORT(timing.reset_hold_ms, UINT32_MAX);
#undef BAD_CONFIG
#undef BAD_PORT
}

/* Check physical recovery prerequisites without actually issuing resets. */
static void test_recovery(void)
{
    uint8_t memory[3][32];
    static const esp8266_recovery_method_t methods[] = {ESP8266_RECOVERY_RESET};
    esp8266_config_t c = test_config(memory);
    esp8266_port_t p = test_port();
    c.recovery.methods = methods; c.recovery.method_count = 1u; c.recovery.max_attempts = 1u;
    c.attach_mode = ESP8266_ATTACH_CONTROLLED_RESET;
    reject(&c, &p);
    p.capabilities = ESP8266_HW_RESET;
    reject(&c, &p);
    p.capabilities |= ESP8266_HW_TX_QUIESCENCE;
    reject(&c, &p);
    p.capabilities |= ESP8266_HW_RX_RETIREMENT;
    reject(&c, &p);
    p.capabilities |= ESP8266_HW_BOOT_QUALIFICATION;
    p.timing.reset_hold_ms = 0u;
    reject(&c, &p);
    p.timing.reset_hold_ms = 1u;
    esp8266_handle_t h = {0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK && calls == 0u);
    ++cases;

    static const esp8266_recovery_method_t power[] = {ESP8266_RECOVERY_POWER_CYCLE};
    static const esp8266_recovery_method_t mixed[] = {
        ESP8266_RECOVERY_RESET, ESP8266_RECOVERY_POWER_CYCLE
    };
    p.capabilities |= ESP8266_HW_POWER;
    c.recovery.methods = power;
    if (ESP8266_ENABLE_POWER_CYCLE) {
        h = (esp8266_handle_t){0};
        assert(esp8266_init(&h, &c, &p) == ESP8266_OK && !calls);
        ++cases;
    } else {
        reject(&c, &p);
        c.recovery.methods = mixed;
        c.recovery.method_count = sizeof(mixed) / sizeof(mixed[0]);
        reject(&c, &p);
    }
}

#if ESP8266_ENABLE_NETWORK
/* Verify no storage mutation on failure and deterministic records after success. */
static void test_network(void)
{
    uint8_t memory[3][32];
    esp8266_connection_t records[2];
    unsigned char before[sizeof(records)];
    memset(records, 0xa5, sizeof(records));
    memcpy(before, records, sizeof(records));
    esp8266_config_t c = test_config(memory);
    const esp8266_port_t p = test_port();
#if ESP8266_ENABLE_TCP
    c.features = ESP8266_FEATURE_TCP;
#elif ESP8266_ENABLE_UDP
    c.features = ESP8266_FEATURE_UDP;
#else
    c.features = ESP8266_FEATURE_TLS;
#endif
    c.network.connections = (esp8266_connection_storage_t){records, 2u};
    c.network.max_rx_chunk_size = 32u; c.network.max_tx_chunk_size = 32u;
    const esp8266_rx_config_t rx[2] = {0};
    c.network.initial_rx = rx; c.network.initial_rx_count = 1u;
    reject(&c, &p);
    assert(memcmp(before, records, sizeof(records)) == 0);
    c.network.initial_rx_count = 2u;
    c.uart.data_bits = 7u;
    reject(&c, &p);
    c.uart.data_bits = 8u;
    esp8266_handle_t h = {0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK);
    assert(records[0].state == ESP8266_CONNECTION_UNKNOWN && !records[1].handle.generation);
    assert(!h.network.table_valid && calls == 0u);
    ++cases;
}
#endif

#if ESP8266_ENABLE_TCP_SERVER && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
static void test_server_config(void)
{
    uint8_t memory[3][32], buffers[2][16];
    esp8266_connection_t records[2];
    esp8266_rx_config_t rx[2] = {0};
    esp8266_config_t c = test_config(memory);
    esp8266_port_t p = test_port();
    c.features = ESP8266_FEATURE_TCP | ESP8266_FEATURE_TCP_SERVER;
    c.network.connections = (esp8266_connection_storage_t){records, 2u};
    c.network.max_rx_chunk_size = c.network.max_tx_chunk_size = 16u;
    c.network.initial_rx = rx;
    c.network.initial_rx_count = 2u;
#if ESP8266_ENABLE_RX_LINEAR_BUFFER
    c.features |= ESP8266_FEATURE_RX_LINEAR;
    const esp8266_rx_storage_mode_t mode = ESP8266_RX_STORAGE_LINEAR;
#else
    c.features |= ESP8266_FEATURE_RX_RING;
    const esp8266_rx_storage_mode_t mode = ESP8266_RX_STORAGE_RING;
#endif
    for (size_t i = 0u; i < 2u; ++i) {
        rx[i].mode = mode;
        rx[i].buffer = (esp8266_buffer_t){buffers[i], sizeof(buffers[i])};
    }
    reject(&c, &p);
    p.capabilities = ESP8266_HW_TX_QUIESCENCE;
    esp8266_config_t bad = c;
    bad.features &= ~ESP8266_FEATURE_TCP;
    reject(&bad, &p);
    bad = c;
    bad.features &= ~(ESP8266_FEATURE_RX_LINEAR | ESP8266_FEATURE_RX_RING);
    reject(&bad, &p);
    bad = c;
    bad.network.initial_rx = NULL;
    bad.network.initial_rx_count = 0u;
    reject(&bad, &p);
    bad = c;
    bad.network.connection_mode = ESP8266_CONNECTION_MODE_SINGLE;
    reject(&bad, &p);
    rx[1].mode = ESP8266_RX_STORAGE_NONE;
    reject(&c, &p);
    rx[1].mode = mode;
    esp8266_handle_t h = {0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK && calls == 0u);
    assert(h.config.features & ESP8266_FEATURE_TCP_SERVER);
    assert(records[1].rx.mode == mode && !h.network.table_valid);
    assert(!h.firmware_caps.known);
    ++cases;
    assert(esp8266_deinit(&h) == ESP8266_OK);
    c.network.initial_rx_count = 1u;
#if ESP8266_ENABLE_SERVER_SHARED_RX && !ESP8266_ENABLE_TCP_CLIENT
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK && !calls);
    assert(records[0].rx.buffer.data == buffers[0] && records[1].rx.buffer.data == buffers[0]);
    assert(esp8266_deinit(&h) == ESP8266_OK);
    ++cases;
    bad = c;
    bad.features &= ~ESP8266_FEATURE_TCP_SERVER;
    reject(&bad, &p);
    const uint32_t incompatible[] = {ESP8266_FEATURE_CUSTOM_AT, ESP8266_FEATURE_UDP,
        ESP8266_FEATURE_TLS, ESP8266_FEATURE_PASSIVE_RX};
    for (size_t i = 0u; i < sizeof(incompatible) / sizeof(incompatible[0]); ++i) {
        bad = c;
        bad.features |= incompatible[i];
        reject(&bad, &p);
    }
    bad = c;
    bad.network.initial_rx = NULL;
    reject(&bad, &p);
#else
    reject(&c, &p);
#endif
}
#endif

#if ESP8266_ENABLE_STATISTICS
/* Optional counters are cleared only after all validation succeeds. */
static void test_statistics(void)
{
    uint8_t memory[3][32];
    esp8266_statistics_t stats = {.uart = {.rx_bytes = 12u}};
    esp8266_config_t c = test_config(memory);
    const esp8266_port_t p = test_port();
    c.statistics = &stats;
    reject(&c, &p);
    assert(stats.uart.rx_bytes == 12u);
    c.features = ESP8266_FEATURE_STATISTICS;
    esp8266_handle_t h = {0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK && stats.uart.rx_bytes == 0u);
    ++cases;
}
#endif

/* Each declared operation requires its corresponding callback. */
static void test_missing_optional(void)
{
    uint8_t memory[3][32];
    const esp8266_config_t c = test_config(memory);
#define MISSING(bit, member) do { esp8266_port_t p = test_port(); \
        p.capabilities = (bit); p.optional.member = NULL; reject(&c, &p); } while (0)
    MISSING(ESP8266_HW_ENABLE, set_enabled);
    MISSING(ESP8266_HW_RESET, set_reset_asserted);
    MISSING(ESP8266_HW_POWER, set_powered);
    MISSING(ESP8266_HW_ABORT, request_abort);
    MISSING(ESP8266_HW_TX_QUIESCENCE, query_tx_idle);
    MISSING(ESP8266_HW_RX_NOTIFICATION, has_rx_work);
    MISSING(ESP8266_HW_RX_RETIREMENT, retire_rx);
    MISSING(ESP8266_HW_BOOT_QUALIFICATION, qualify_boot);
    MISSING(ESP8266_HW_SOFTWARE_RESET_EPOCH, prepare_software_reset);
#if ESP8266_ENABLE_BOOT_MANAGEMENT
    MISSING(ESP8266_HW_BOOT, set_bootloader);
#endif
#if ESP8266_ENABLE_UART_RECONFIGURATION
    MISSING(ESP8266_HW_RECONFIGURE, configure_uart);
#endif
#undef MISSING
    esp8266_port_t p = test_port();
    p.optional = (esp8266_optional_ops_t){0};
    esp8266_handle_t h = {0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK);
    ++cases;
}

#if ESP8266_ENABLE_PROFILE_ESP_AT_2_3
/* A user profile is a declaration, not proof of the connected module identity. */
static void test_profile(void)
{
    uint8_t memory[3][32];
    static const uint8_t identity[] = "test-profile";
    static const char *const entries[] = {[ESP8266_CMD_AT] = "AT"};
    static const esp8266_command_rule_t rules[1][ESP8266_AT_TYPE_COUNT] = {
        [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = {.supported = true}
    };
    esp8266_profile_t profile = {
        .commands = {entries, 1u}, .rules = rules, .rule_count = 1u,
        .identity = {identity, sizeof(identity) - 1u}, .family = ESP8266_FIRMWARE_ESP_AT,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    const esp8266_profile_t *profiles[] = {&profile};
    esp8266_config_t c = test_config(memory);
    const esp8266_port_t p = test_port();
    c.profile_registry = (esp8266_profile_registry_t){profiles, 1u};
    profile.capabilities.supported = ESP8266_FW_BASE_AT;
    reject(&c, &p);
    profile.capabilities.known = ESP8266_FW_BASE_AT;
    profile.grammar = ESP8266_GRAMMAR_CUSTOM;
    reject(&c, &p);
    profile.grammar = ESP8266_GRAMMAR_ESP_AT_2_3;
    esp8266_handle_t h = {0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK);
    assert(h.profile == NULL && h.firmware_caps.known == 0u);
    ++cases;
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
    esp8266_compact_rule_t compact[] = {
        {ESP8266_CMD_AT, ESP8266_AT_EXECUTE, {.supported = true}},
        {ESP8266_CMD_AT, ESP8266_AT_QUERY, {.supported = true}},
        {ESP8266_CMD_GMR, ESP8266_AT_EXECUTE, {.supported = true}}
    };
    profile.compact_rules = compact;
    profile.compact_rule_count = sizeof(compact) / sizeof(compact[0]);
    reject(&c, &p); /* Both representations. */
    profile.rules = NULL;
    profile.rule_count = 0u;
    h = (esp8266_handle_t){0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK && !calls);
    ++cases;
    profile.compact_rule_count = 0u;
    reject(&c, &p);
    profile.compact_rule_count = (size_t)ESP8266_CMD_COUNT * ESP8266_AT_TYPE_COUNT + 1u;
    reject(&c, &p);
    profile.compact_rule_count = sizeof(compact) / sizeof(compact[0]);
    profile.compact_rules = NULL;
    reject(&c, &p);
    profile.compact_rules = compact;
    const esp8266_compact_rule_t original = compact[1];
    for (unsigned int i = 0u; i < 9u; ++i) {
        compact[1] = original;
        switch (i) {
        case 0u: compact[1] = compact[0]; break;
        case 1u: compact[1].id = ESP8266_CMD_COUNT; break;
        case 2u: compact[1].form = ESP8266_AT_TYPE_COUNT; break;
        case 3u: compact[1].id = ESP8266_CMD_PING; break;
        case 4u: compact[1].rule.supported = false; break;
        case 5u: compact[1].rule.effects = UINT32_MAX; break;
        case 6u: compact[1].rule.required_capabilities = UINT32_MAX; break;
        case 7u: compact[1].rule.completion = ESP8266_COMPLETION_CUSTOM + 1; break;
        default: compact[1].rule.syntax = ESP8266_AT_SYNTAX_CUSTOM + 1; break;
        }
        reject(&c, &p);
    }
#endif
}
#endif

#if ESP8266_ENABLE_EVENT_QUEUE
/* Queue storage is not cleared or published during init. */
static void test_event_storage(void)
{
    uint8_t memory[3][32];
    esp8266_event_t events[2];
    unsigned char before[sizeof(events)];
    memset(events, 0x5a, sizeof(events));
    memcpy(before, events, sizeof(events));
    esp8266_config_t c = test_config(memory);
    const esp8266_port_t p = test_port();
    c.features = ESP8266_FEATURE_EVENT_QUEUE;
    reject(&c, &p);
    c.event_storage = (esp8266_event_storage_t){events, 2u};
    esp8266_handle_t h = {0};
    assert(esp8266_init(&h, &c, &p) == ESP8266_OK);
    assert(h.event_queue.count == 0u && memcmp(before, events, sizeof(events)) == 0);
    ++cases;
}
#endif

int main(void)
{
    test_lifecycle();
    test_capabilities();
    test_invalid();
    {
        uint8_t memory[3][32];
        esp8266_config_t config = test_config(memory);
        const esp8266_port_t port = test_port();
        config.workspace.command = (esp8266_buffer_t){memory[0] + 1u, 31u};
        reject(&config, &port);
        config = test_config(memory);
        config.workspace.line = (esp8266_buffer_t){memory[1] + 1u, 31u};
        reject(&config, &port);
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
        config = test_config(memory);
        config.workspace.tx_chunk = (esp8266_buffer_t){memory[2] + 1u, 31u};
        reject(&config, &port);
#endif
    }
    test_recovery();
    test_missing_optional();
#if ESP8266_ENABLE_PROFILE_ESP_AT_2_3
    test_profile();
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    test_event_storage();
#endif
#if ESP8266_ENABLE_NETWORK
    test_network();
#endif
#if ESP8266_ENABLE_TCP_SERVER && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    test_server_config();
#endif
#if ESP8266_ENABLE_STATISTICS
    test_statistics();
#endif
    printf("PASS: %u test groups/cases; %u backend calls\n", cases, calls);
    return 0;
}
