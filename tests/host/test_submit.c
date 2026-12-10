/** @file test_submit.c
 * @brief Admission, ownership and rejection tests using synthetic qualified READY state.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_CUSTOM_AT
#define SPAN(text) {(const uint8_t *)(text), sizeof(text) - 1u}
#define CAPS (ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE | ESP8266_FW_TCP_CLIENT | \
              ESP8266_FW_TLS_CLIENT | ESP8266_FW_MULTI_CONNECTION)
#define READ_RULE {.supported = true, .required_capabilities = ESP8266_FW_BASE_AT}
static const char *const stems[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR",
    [ESP8266_CMD_SYSRAM] = "AT+SYSRAM", [ESP8266_CMD_CWMODE] = "AT+CWMODE",
    [ESP8266_CMD_CWSTATE] = "AT+CWSTATE", [ESP8266_CMD_CIPSTATUS] = "AT+CIPSTATUS",
    [ESP8266_CMD_CIPSEND] = "AT+CIPSEND", [ESP8266_CMD_RST] = "AT+RST"
};
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = READ_RULE,
    [ESP8266_CMD_GMR][ESP8266_AT_EXECUTE] = READ_RULE,
    [ESP8266_CMD_SYSRAM][ESP8266_AT_EXECUTE] = READ_RULE,
    [ESP8266_CMD_CWMODE][ESP8266_AT_QUERY] = READ_RULE,
    [ESP8266_CMD_CWSTATE][ESP8266_AT_QUERY] = READ_RULE,
    [ESP8266_CMD_CIPSTATUS][ESP8266_AT_EXECUTE] = READ_RULE,
    [ESP8266_CMD_RST][ESP8266_AT_EXECUTE] = READ_RULE, /* Maliciously inaccurate rule. */
    [ESP8266_CMD_CWMODE][ESP8266_AT_SET] = READ_RULE,
    [ESP8266_CMD_CIPSEND][ESP8266_AT_SET] = {
        .supported = true, .effects = ESP8266_AT_EFFECT_NETWORK,
        .completion = ESP8266_COMPLETION_PROMPT_SEND
    }
};
static const esp8266_profile_t profile = {
    .commands = {stems, ESP8266_CMD_COUNT}, .rules = rules, .rule_count = ESP8266_CMD_COUNT,
    .limits = {.max_command_length = 256u, .max_send_length = 1460u, .max_connections = 5u},
    .family = ESP8266_FIRMWARE_ESP_AT, .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};
typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    uint8_t line[32], wire[64], rx[16], response[16], payload[8];
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    uint8_t tx[8];
#endif
#if ESP8266_ENABLE_NETWORK
    esp8266_connection_t links[2];
#endif
#if ESP8266_ENABLE_STATISTICS
    esp8266_statistics_t stats;
#endif
#if ESP8266_ENABLE_LOGGING
    esp8266_log_record_t log;
    unsigned logs;
#endif
    unsigned clocks;
    esp8266_time_t now;
} fixture_t;

static esp8266_time_t clock_now(void *context)
{
    fixture_t *f = context;
    ++f->clocks;
    return f->now;
}

#if ESP8266_ENABLE_LOGGING
static void log_record(void *context, const esp8266_log_record_t *record)
{
    fixture_t *f = context;
    ++f->logs;
    f->log = *record;
    assert(f->handle.terminal.state == ESP8266_MAILBOX_RESERVED);
}
#endif

/* Inject protocol state explicitly: there is no actual probe or UART execution yet. */
static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    memset(f->wire, 0xA5, sizeof(f->wire));
    memset(f->response, 0xA5, sizeof(f->response));
    f->now = UINT32_MAX - 2u;
    f->port.context = f;
    f->port.required.now_ms = clock_now;
    esp8266_handle_t *h = &f->handle;
    h->port = &f->port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    h->next_transaction_id = 1u;
    h->firmware_caps = (esp8266_firmware_caps_t){CAPS, CAPS};
    h->config.features = ESP8266_FEATURE_CUSTOM_AT;
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.command = (esp8266_buffer_t){f->wire, sizeof(f->wire)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->rx, sizeof(f->rx)};
    h->config.timeouts = (esp8266_timeout_config_t){
        .tx_ms = 5u, .command_ms = 20u, .prompt_ms = 10u, .send_result_ms = 30u,
        .overall_ms = 100u
    };
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    memset(f->tx, 0xA5, sizeof(f->tx));
    h->config.workspace.tx_chunk = (esp8266_buffer_t){f->tx, sizeof(f->tx)};
#endif
#if ESP8266_ENABLE_STATISTICS
    h->config.features |= ESP8266_FEATURE_STATISTICS;
    h->config.statistics = &f->stats;
#endif
#if ESP8266_ENABLE_LOGGING
    h->config.features |= ESP8266_FEATURE_LOGGING;
    h->config.logging = (esp8266_log_config_t){log_record, f, ESP8266_LOG_INFO};
#endif
}

static esp8266_command_t read_command(fixture_t *f)
{
    return (esp8266_command_t){.command = SPAN("AT+GMR"),
        .response = {f->response, sizeof(f->response)}};
}

/* Failures must leave every live state and byte untouched (BUSY statistics excepted). */
static void reject(fixture_t *f, const esp8266_command_t *c, esp8266_status_t expected)
{
    unsigned char before[sizeof(*f)];
    memcpy(before, f, sizeof(*f));
    esp8266_transaction_id_t id = 0xABCDu;
    assert(esp8266_submit(&f->handle, c, &id) == expected);
    assert(id == 0xABCDu);
#if ESP8266_ENABLE_STATISTICS
    if (expected == ESP8266_ERROR_BUSY) {
        fixture_t old;
        memcpy(&old, before, sizeof(old));
        if (old.stats.transaction.busy_rejections != UINT32_MAX) {
            ++old.stats.transaction.busy_rejections;
        }
        if (old.stats.transaction.busy_rejections == UINT32_MAX) {
            old.stats.saturated = true;
        }
        memcpy(before + offsetof(fixture_t, stats), &old.stats, sizeof(old.stats));
    }
#endif
    assert(memcmp(before, f, sizeof(*f)) == 0);
}

static void test_partial_aliases(void)
{
    fixture_t f;
    setup(&f);
    esp8266_command_t c = read_command(&f);
    c.response = (esp8266_buffer_t){f.line + 1u, sizeof(f.line) - 1u};
    reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
    uint8_t *const work[] = {f.wire, f.line, f.rx
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
        , f.tx
#endif
    };
    for (size_t j = 0u; j < sizeof(work) / sizeof(work[0]); ++j) {
        /* Response may not overlap any workspace, even at its exact base. */
        c = read_command(&f);
        c.response = (esp8266_buffer_t){work[j], 1u};
        reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
        c.response.data = work[j] + 1u;
        reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
        if (j != 0u) {
            /* Only the command workspace base allows in-place command text. */
            memcpy(work[j], "AT+GMR", 6u);
            c = read_command(&f);
            c.command = (esp8266_const_buffer_t){work[j], 6u};
            reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
        }
    }
    c = read_command(&f);
    memcpy(f.wire + 1u, "AT+GMR", 6u);
    c.command = (esp8266_const_buffer_t){f.wire + 1u, 6u};
    reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
    memcpy(f.wire, "AT+GMR", 6u);
    c.command = (esp8266_const_buffer_t){f.wire, 6u};
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(&f.handle, &c, &id) == ESP8266_PENDING);
    assert(id == 1u && !memcmp(f.wire, "AT+GMR\r\n", 8u));
}

/* Admission must sample the clock before modifying transaction or workspace. */
static esp8266_time_t clock_before_admission(void *context)
{
    const fixture_t *f = context;
    assert(f->handle.transaction.state == ESP8266_TRANSACTION_IDLE);
    assert(f->handle.transaction.command_offset == 7u);
    assert(f->handle.terminal.state == ESP8266_MAILBOX_EMPTY);
    assert(f->handle.next_transaction_id == 1u && f->wire[0] == 0xA5u);
    return clock_now(context);
}

static void test_admission(void)
{
    fixture_t f;
    setup(&f);
    esp8266_command_t c = read_command(&f);
    uint8_t text[] = "AT+GMR";
    c.command.data = text;
    c.options.overall_timeout_ms = 10u;
    /* Synthetic stale progress in an idle context must not survive commit. */
    f.handle.transaction.command_offset = 7u;
    f.handle.transaction.payload_offset = 3u;
    f.handle.transaction.response_length = 4u;
    f.handle.transaction.echo_seen = true;
    f.handle.transaction.wire_exposed = true;
    f.port.required.now_ms = clock_before_admission;
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(&f.handle, &c, &id) == ESP8266_PENDING);
    assert(id == 1u && f.handle.next_transaction_id == 2u);
    assert(f.clocks == 1u && f.handle.terminal.state == ESP8266_MAILBOX_RESERVED);
    const esp8266_transaction_context_t *t = &f.handle.transaction;
    assert(t->id == id && t->session_id == 7u && t->state == ESP8266_TRANSACTION_COMMAND_TX);
    assert(t->command_offset == 0u && t->payload_offset == 0u && t->response_length == 0u);
    assert(!t->echo_seen && !t->wire_exposed);
    assert(t->started_ms == f.now && t->phase_deadline_ms == 2u && t->overall_deadline_ms == 7u);
    assert(t->phase_deadline_valid && t->overall_deadline_valid);
    assert(t->command.options.response_timeout_ms == 20u && t->command_length == 8u);
    assert(t->command.command.data == f.wire && t->command.command.length == 6u);
    assert(!f.handle.tx_quiescence_required && f.handle.synchronized);
    text[0] = 'X';
    assert(memcmp(f.wire, "AT+GMR\r\n", 8u) == 0 && f.wire[8] == 0xA5u);
    assert(f.response[0] == 0xA5u);
#if ESP8266_ENABLE_STATISTICS
    assert(f.stats.transaction.accepted == 1u);
    f.stats.transaction.busy_rejections = UINT32_MAX - 1u;
#endif
#if ESP8266_ENABLE_LOGGING
    assert(f.logs == 1u && f.log.transaction_id == id && f.log.session_id == 7u);
    assert(f.log.code == ESP8266_LOG_CODE_COMMAND_ACCEPTED && f.log.value == 0u);
#endif
    reject(&f, &c, ESP8266_ERROR_BUSY);
#if ESP8266_ENABLE_STATISTICS
    assert(f.stats.transaction.busy_rejections == UINT32_MAX && f.stats.saturated);
#endif
    assert(esp8266_deinit(&f.handle) == ESP8266_ERROR_BUSY);
}

static void test_forms(void)
{
    static const char *const accepted[] = {"AT", "AT+GMR", "AT+SYSRAM", "AT+CWMODE?",
        "AT+CWSTATE?", "AT+CIPSTATUS"};
    static const char *const rejected[] = {"AT+RST", "AT+CWMODE=1", "AT+CIPSEND", "AT+BOGUS",
        "AT+GMR?", "ATE0", "AT+GMR ", "AT+GMR;AT+RST", "AT+RESTORE", "AT+CIPMODE=1"};
    fixture_t f;
    for (size_t i = 0u; i < sizeof(accepted) / sizeof(*accepted); ++i) {
        setup(&f);
        esp8266_command_t c = read_command(&f);
        c.command = (esp8266_const_buffer_t){(const uint8_t *)accepted[i], strlen(accepted[i])};
        esp8266_transaction_id_t id;
        assert(esp8266_submit(&f.handle, &c, &id) == ESP8266_PENDING);
    }
    for (size_t i = 0u; i < sizeof(rejected) / sizeof(*rejected); ++i) {
        setup(&f);
        esp8266_command_t c = read_command(&f);
        c.command = (esp8266_const_buffer_t){(const uint8_t *)rejected[i], strlen(rejected[i])};
        reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    }
}

static void test_validation(void)
{
    fixture_t f;
    setup(&f);
    esp8266_command_t c = read_command(&f);
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(NULL, &c, &id) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_submit(&f.handle, NULL, &id) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_submit(&f.handle, &c, NULL) == ESP8266_ERROR_INVALID_ARG);
    f.handle.state = ESP8266_STATE_UNINITIALIZED;
    reject(&f, &c, ESP8266_ERROR_NOT_INITIALIZED);
    f.handle.state = ESP8266_STATE_READY;
    f.handle.config.features &= (uint32_t)~ESP8266_FEATURE_CUSTOM_AT;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.handle.config.features |= ESP8266_FEATURE_CUSTOM_AT;
    f.handle.terminal.state = ESP8266_MAILBOX_PENDING;
    reject(&f, &c, ESP8266_ERROR_BUSY);
    f.handle.terminal.state = ESP8266_MAILBOX_EMPTY;
    f.handle.tx_quiescence_required = true;
    reject(&f, &c, ESP8266_ERROR_INVALID_STATE);
    f.handle.tx_quiescence_required = false;
    f.handle.parser.line_length = 1u;
    reject(&f, &c, ESP8266_ERROR_INVALID_STATE);
    f.handle.parser.line_length = 0u;
    f.handle.parser.cr_pending = true;
    reject(&f, &c, ESP8266_ERROR_INVALID_STATE);
    f.handle.parser.cr_pending = false;
    f.handle.next_transaction_id = 0u;
    reject(&f, &c, ESP8266_ERROR_ID_EXHAUSTED);
    f.handle.next_transaction_id = 1u;
    f.handle.firmware_caps.known &= (uint32_t)~ESP8266_FW_NORMAL_MODE;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.handle.firmware_caps.known = CAPS;
    c.effects = ESP8266_AT_EFFECT_RESET;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    c.effects = ESP8266_AT_EFFECT_NONE;
    c.options.tx_timeout_ms = UINT32_C(0x80000000);
    reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
    c.options.tx_timeout_ms = 0u;
    c.response = f.handle.config.workspace.line;
    reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
    c = read_command(&f);
    c.command.length = SIZE_MAX;
    reject(&f, &c, ESP8266_ERROR_BUFFER_OVERFLOW);
}

static void test_boundaries(void)
{
    fixture_t f;
    setup(&f);
    esp8266_command_t c = read_command(&f);
    for (size_t i = 0u; i < 8u; ++i) {
        f.handle.config.workspace.command.capacity = i;
        reject(&f, &c, ESP8266_ERROR_BUFFER_OVERFLOW);
    }
    f.handle.config.workspace.command.capacity = 8u;
    esp8266_profile_t short_profile = profile;
    short_profile.limits.max_command_length = 7u;
    f.handle.profile = &short_profile;
    reject(&f, &c, ESP8266_ERROR_BUFFER_OVERFLOW);
    f.handle.profile = &profile;
    for (unsigned i = 0u; i <= 0x7Fu; ++i) {
        if (i < 0x20u || i == 0x7Fu) {
            const uint8_t text[] = {'A', 'T', (uint8_t)i};
            c.command = (esp8266_const_buffer_t){text, sizeof(text)};
            reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
        }
    }
    c = read_command(&f);
    esp8266_profile_t no_stems = profile;
    no_stems.commands = (esp8266_command_table_t){0};
    f.handle.profile = &no_stems;
#if !ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
#else
    esp8266_transaction_id_t fallback_id;
    assert(esp8266_submit(&f.handle, &c, &fallback_id) == ESP8266_PENDING);
    setup(&f);
    f.handle.config.workspace.command.capacity = 8u;
#endif
    f.handle.profile = &profile;
    static const char *const wrong[ESP8266_CMD_COUNT] = {[ESP8266_CMD_GMR] = "AT+RST"};
    f.handle.config.command_table = (esp8266_command_table_t){wrong, ESP8266_CMD_COUNT};
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.handle.config.command_table = (esp8266_command_table_t){0};
    memcpy(f.wire, "AT+GMR", 6u);
    c.command.data = f.wire;
    f.handle.next_transaction_id = UINT32_MAX;
    esp8266_transaction_id_t id;
    assert(esp8266_submit(&f.handle, &c, &id) == ESP8266_PENDING);
    assert(id == UINT32_MAX && f.handle.next_transaction_id == 0u);
    assert(memcmp(f.wire, "AT+GMR\r\n", 8u) == 0);
}

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
static void setup_send(fixture_t *f)
{
    setup(f);
    esp8266_handle_t *h = &f->handle;
    h->config.network.connections = (esp8266_connection_storage_t){f->links, 2u};
    h->network.mode = ESP8266_CONNECTION_MODE_MULTIPLE;
    h->network.table_valid = true;
    f->links[0].handle = (esp8266_connection_handle_t){7u, 42u, 1u};
    f->links[0].state = ESP8266_CONNECTION_OPEN;
    f->links[0].role = ESP8266_ROLE_CLIENT;
#if ESP8266_ENABLE_TCP
    h->config.features |= ESP8266_FEATURE_TCP;
    f->links[0].transport = ESP8266_TRANSPORT_TCP;
#else
    h->config.features |= ESP8266_FEATURE_TLS;
    f->links[0].transport = ESP8266_TRANSPORT_TLS;
#endif
    f->payload[0] = 0u;
    f->payload[1] = '\r';
    f->payload[2] = '\n';
}

static esp8266_command_t send_command(fixture_t *f)
{
    return (esp8266_command_t){.command = SPAN("AT+CIPSEND=1,3"),
        .payload = {f->payload, 3u}, .effects = ESP8266_AT_EFFECT_NETWORK,
        .completion = ESP8266_COMPLETION_PROMPT_SEND};
}

static void test_send(void)
{
    fixture_t f;
    setup_send(&f);
    esp8266_command_t c = send_command(&f);
    static const char *const invalid[] = {"AT+CIPSEND=1,2", "AT+CIPSEND=1,4", "AT+CIPSEND=1,0",
        "AT+CIPSEND=1,4294967296", "AT+CIPSEND=4294967296,3", "AT+CIPSEND=65536,3",
        "AT+CIPSEND=1,3,\"host\",80", "AT+CIPSEND=3", "AT+CIPSENDEX=1,3",
        "AT+CIPSEND=1,+3", "AT+CIPSEND=1,", "AT+CIPSEND=,3", "AT+CIPSEND=1,3x"};
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        c.command = (esp8266_const_buffer_t){(const uint8_t *)invalid[i], strlen(invalid[i])};
        reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    }
    c = send_command(&f);
    esp8266_profile_t limited = profile;
    limited.limits.max_send_length = 2u;
    f.handle.profile = &limited;
    reject(&f, &c, ESP8266_ERROR_BUFFER_OVERFLOW);
    limited.limits.max_send_length = 0u;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.handle.profile = &profile;
    const uint8_t *const work[] = {f.wire, f.line, f.rx
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
        , f.tx
#endif
    };
    for (size_t j = 0u; j < sizeof(work) / sizeof(work[0]); ++j) {
        c.payload.data = work[j];
        reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
        c.payload.data = work[j] + 1u;
        reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
    }
    c = send_command(&f);
    f.links[0].handle.generation = 0u;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.links[0].handle.generation = 42u;
    f.links[0].handle.session_id = 6u;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.links[0].handle.session_id = 7u;
    f.links[0].rx_data_lost = true;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.links[0].rx_data_lost = false;
    f.links[1] = f.links[0];
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.links[1] = (esp8266_connection_t){0};
    f.handle.network.table_valid = false;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.handle.network.table_valid = true;
    f.handle.firmware_caps.supported &= (uint32_t)~ESP8266_FW_MULTI_CONNECTION;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    f.handle.firmware_caps.supported = CAPS;
    esp8266_transaction_id_t id;
    assert(esp8266_submit(&f.handle, &c, &id) == ESP8266_PENDING);
    assert(f.handle.transaction.target.generation == 42u);
    assert(f.handle.transaction.target.link_id == 1u);
    assert(f.handle.transaction.command.payload.data == f.payload);
    assert(f.handle.transaction.command.payload.length == 3u);
    setup_send(&f);
    f.handle.network.mode = ESP8266_CONNECTION_MODE_SINGLE;
    f.links[0].handle.link_id = 0u;
    c = send_command(&f);
    c.command = (esp8266_const_buffer_t)SPAN("AT+CIPSEND=3");
    assert(esp8266_submit(&f.handle, &c, &id) == ESP8266_PENDING);
    assert(f.handle.transaction.target.link_id == 0u);
}

#if ESP8266_ENABLE_TX_STREAM
static esp8266_status_t provider(void *context, uint32_t offset,
    esp8266_buffer_t *destination, size_t *written)
{
    (void)context; (void)offset; (void)destination; (void)written;
    assert(false); /* Provider must not run in admission. */
    return ESP8266_ERROR_PORT;
}
#endif

static void test_ownership(void)
{
    fixture_t f;
    setup_send(&f);
    esp8266_command_t c = send_command(&f);
    c.tx_mode = ESP8266_TX_COPY;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    c.tx_mode = ESP8266_TX_STREAM;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
#if ESP8266_ENABLE_TX_COPY
    setup_send(&f);
    c = send_command(&f);
    c.tx_mode = ESP8266_TX_COPY;
    f.handle.config.features |= ESP8266_FEATURE_TX_COPY;
    f.handle.config.workspace.tx_chunk.capacity = 2u;
    reject(&f, &c, ESP8266_ERROR_BUFFER_OVERFLOW);
    f.handle.config.workspace.tx_chunk.capacity = 3u;
    esp8266_transaction_id_t id;
    assert(esp8266_submit(&f.handle, &c, &id) == ESP8266_PENDING);
    f.payload[1] = 'X';
    assert(f.handle.transaction.command.payload.data == f.tx);
    assert(memcmp(f.tx, "\0\r\n", 3u) == 0 && f.tx[3] == 0xA5u);
#endif
#if ESP8266_ENABLE_TX_STREAM
    setup_send(&f);
    c = send_command(&f);
    c.tx_mode = ESP8266_TX_STREAM;
    f.handle.config.features |= ESP8266_FEATURE_TX_STREAM;
    c.provider = provider;
    c.stream_length = 3u;
    reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
    c.payload = (esp8266_const_buffer_t){0};
    c.provider = NULL;
    reject(&f, &c, ESP8266_ERROR_INVALID_ARG);
    c.provider = provider;
    c.stream_length = 4u;
    reject(&f, &c, ESP8266_ERROR_UNSUPPORTED);
    c.stream_length = 3u;
    esp8266_transaction_id_t stream_id;
    assert(esp8266_submit(&f.handle, &c, &stream_id) == ESP8266_PENDING);
    assert(f.handle.transaction.command.provider == provider);
    assert(f.handle.transaction.command.stream_length == 3u && f.tx[0] == 0xA5u);
#endif
}
#endif
#endif

int main(void)
{
#if ESP8266_ENABLE_CUSTOM_AT
    test_admission();
    test_partial_aliases();
    test_forms();
    test_validation();
    test_boundaries();
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
    test_send();
    test_ownership();
#endif
    puts("PASS: submit admission, rule checks, deadlines, ID exhaustion and ownership");
#else
    puts("SKIP: submit excluded by configuration");
#endif
    return 0;
}
