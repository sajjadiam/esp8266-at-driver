/** @file test_stop.c
 * @brief T07 stop decisions, late-line quarantine and actual admission chains.
 */
#include "esp8266_transaction.h"
#include "esp8266_parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define NOW (UINT32_MAX - UINT32_C(2))

static const char *const stems[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_AT] = "AT"
};
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = {
        .supported = true, .required_capabilities = ESP8266_FW_BASE_AT
    }
};
static const esp8266_profile_t profile = {
    .commands = {stems, ESP8266_CMD_COUNT}, .rules = rules, .rule_count = ESP8266_CMD_COUNT,
    .limits.max_command_length = 256u, .family = ESP8266_FIRMWARE_ESP_AT,
    .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    uint8_t command[8], response[8], payload[8], line[32], chunk[32];
    esp8266_tx_result_t next_tx;
    size_t writes, reads, clocks, idle_calls, backend_offset;
    esp8266_time_t now;
} fixture_t;

static esp8266_time_t clock_now(void *context)
{
    fixture_t *f = context;
    ++f->clocks;
    return f->now;
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *data, size_t length)
{
    fixture_t *f = context;
    ++f->writes;
    assert(data && length && f->next_tx.accepted <= length);
    assert(f->h.tx_quiescence_required && f->h.transaction.wire_exposed);
    return f->next_tx;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    const uint8_t late[] = "OK\r\n";
    ++f->reads;
    if (!capacity) {
        assert(!data);
        return (esp8266_rx_result_t){0};
    }
    size_t n = sizeof(late) - 1u - f->backend_offset;
    if (n > capacity) {
        n = capacity;
    }
    memcpy(data, late + f->backend_offset, n);
    f->backend_offset += n;
    return (esp8266_rx_result_t){.count = n};
}

static esp8266_io_status_t tx_idle(void *context)
{
    fixture_t *f = context;
    ++f->idle_calls;
    return ESP8266_IO_OK;
}

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    f->now = NOW;
    f->port.context = f;
    f->port.required = (esp8266_required_ops_t){read_rx, write_tx, clock_now};
    f->port.capabilities = ESP8266_HW_TX_QUIESCENCE;
    f->port.optional.query_tx_idle = tx_idle;
    memcpy(f->command, "AT\r\n", 4u);
    memset(f->response, 0xA5, sizeof(f->response));
    memset(f->payload, 0x5A, sizeof(f->payload));
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    h->next_transaction_id = 43u;
    h->fault.valid = true;
    h->fault.status = ESP8266_ERROR_UART;
    h->last_error = ESP8266_ERROR_UART;
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.command = (esp8266_buffer_t){f->command, sizeof(f->command)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->terminal.state = ESP8266_MAILBOX_RESERVED;
    h->transaction = (esp8266_transaction_context_t){
        .command = {.command = {f->command, 2u}, .response = {f->response, sizeof(f->response)}},
        .command_length = 4u, .id = 42u, .session_id = 7u,
        .state = ESP8266_TRANSACTION_COMMAND_TX, .started_ms = NOW,
        .phase_deadline_valid = true, .overall_deadline_valid = true,
        .phase_deadline_ms = NOW + UINT32_C(5), .overall_deadline_ms = NOW + UINT32_C(20)
    };
#if ESP8266_ENABLE_NETWORK
    h->network.table_valid = true;
#endif
}

static void unchanged_stop(fixture_t *f, esp8266_time_t now, esp8266_status_t expected)
{
    unsigned char before[sizeof(*f)];
    memcpy(before, f, sizeof(*f));
    assert(esp8266_transaction_stop_step(&f->h, now) == expected);
    assert(!memcmp(before, f, sizeof(*f)));
}

/* Inject phase/exposure combinations independently of the executor. */
static void select_phase(fixture_t *f, unsigned int variant)
{
    esp8266_transaction_context_t *t = &f->h.transaction;
    if (variant >= 1u && variant <= 7u) {
        t->wire_exposed = true;
        f->h.tx_quiescence_required = true;
    }
    switch (variant) {
    case 0u: case 1u: break;
    case 2u: t->command_offset = 2u; break;
    case 3u: t->state = ESP8266_TRANSACTION_WAIT_RESPONSE; break;
    case 4u: t->state = ESP8266_TRANSACTION_WAIT_PROMPT; break;
    case 5u: t->state = ESP8266_TRANSACTION_PAYLOAD_TX; t->payload_offset = 3u; break;
    case 6u: t->state = ESP8266_TRANSACTION_WAIT_SEND_RESULT; t->payload_offset = 8u; break;
    case 7u: t->state = ESP8266_TRANSACTION_CANCELING; break;
    case 8u: f->h.tx_quiescence_required = true; break;
    default: t->response_length = 1u; break;
    }
    if (t->state != ESP8266_TRANSACTION_COMMAND_TX) {
        t->command_offset = 4u;
    }
}

static void check_stopped(fixture_t *f, esp8266_time_t now, esp8266_status_t expected,
                          esp8266_outcome_t outcome)
{
    esp8266_handle_t *h = &f->h;
    const esp8266_transaction_context_t old = h->transaction;
    const bool quiescence = h->tx_quiescence_required;
    const bool trusted = outcome == ESP8266_OUTCOME_NOT_EXECUTED;
    assert(esp8266_transaction_stop_step(h, now) == ESP8266_OK);
    assert(h->terminal.state == ESP8266_MAILBOX_PENDING);
    assert(h->transaction.state == ESP8266_TRANSACTION_TERMINAL);
    assert(!h->transaction.command.command.data && !h->transaction.command.response.data);
    assert(!h->transaction.command.payload.data && !h->transaction.cancel_requested);
    assert(!h->transaction.phase_deadline_valid && !h->transaction.overall_deadline_valid);
    assert(h->synchronized == trusted && h->tx_quiescence_required == quiescence);
    assert(h->state == (trusted ? ESP8266_STATE_READY : ESP8266_STATE_UNSYNCHRONIZED));
    assert(h->parser.state == (trusted ? ESP8266_PARSER_TEXT : ESP8266_PARSER_LOST));
    assert(h->parser.chunk_offset == (trusted ? 1u : 0u));
    assert(h->parser.chunk_length == (trusted ? 4u : 0u));
    assert(h->session_id == 7u && h->next_transaction_id == 43u);
    assert(h->fault.valid && h->fault.status == ESP8266_ERROR_UART);
    assert(h->last_error == ESP8266_ERROR_UART);
#if ESP8266_ENABLE_NETWORK
    assert(h->network.table_valid == trusted);
#endif
    const esp8266_transaction_result_t *r = &h->terminal.result;
    assert(r->status == expected && r->outcome == outcome && r->timestamp_ms == now);
    assert(r->phase == old.state && r->transaction_id == old.id && r->session_id == old.session_id);
    assert(r->bytes_accepted == old.payload_offset && r->response_length == old.response_length);
    assert(!r->bytes_confirmed_valid && !r->bytes_confirmed);
    assert(!f->writes && !f->reads && !f->clocks && !f->idle_calls);
    unchanged_stop(f, now, ESP8266_ERROR_INVALID_STATE);
    esp8266_transaction_result_t taken;
    assert(esp8266_take_result(h, &taken) == ESP8266_OK && taken.status == expected);
    assert(h->synchronized == trusted && h->terminal.state == ESP8266_MAILBOX_EMPTY);
    for (size_t i = 0u; i < sizeof(f->payload); ++i) {
        assert(f->payload[i] == 0x5Au && f->response[i] == 0xA5u);
    }
}

static void test_stop_matrix(void)
{
    const esp8266_time_t times[] = {NOW, 0u, UINT32_C(100)};
    for (size_t k = 0u; k < sizeof(times) / sizeof(times[0]); ++k) {
        const esp8266_time_t now = times[k];
        for (unsigned int phase = 0u; phase < 10u; ++phase) {
            for (unsigned int trigger = 0u; trigger < 6u; ++trigger) {
                fixture_t f;
                setup(&f);
                select_phase(&f, phase);
                esp8266_transaction_context_t *t = &f.h.transaction;
                t->started_ms = now - UINT32_C(1);
                t->phase_deadline_ms = now + UINT32_C(1);
                t->overall_deadline_ms = now + UINT32_C(2);
                t->cancel_requested = trigger == 1u || trigger == 5u;
                if (trigger == 2u || trigger >= 4u) {
                    t->phase_deadline_ms = now;
                }
                if (trigger == 3u || trigger == 4u) {
                    t->overall_deadline_ms = now - UINT32_C(1);
                }
                f.h.parser.chunk_offset = 1u;
                f.h.parser.chunk_length = 4u;
                if (!trigger && phase != 7u) {
                    unchanged_stop(&f, now, ESP8266_PENDING);
                    continue;
                }
                check_stopped(&f, now, trigger >= 2u ? ESP8266_ERROR_TIMEOUT :
                    ESP8266_ERROR_CANCELED, phase == 0u ? ESP8266_OUTCOME_NOT_EXECUTED :
                    ESP8266_OUTCOME_UNKNOWN);
            }
        }
    }
}

static void test_stop_rejections(void)
{
    fixture_t f;
    assert(esp8266_transaction_stop_step(NULL, NOW) == ESP8266_ERROR_INVALID_ARG);
    for (unsigned int i = 0u; i < 10u; ++i) {
        setup(&f);
        switch (i) {
        case 0u: f.h.state = ESP8266_STATE_UNINITIALIZED; break;
        case 1u: f.h.port = NULL; break;
        case 2u: f.h.terminal.state = ESP8266_MAILBOX_EMPTY; break;
        case 3u: f.h.terminal.state = ESP8266_MAILBOX_PENDING; break;
        case 4u: f.h.transaction.id = 0u; break;
        case 5u: f.h.transaction.session_id = 0u; break;
        case 6u: f.h.transaction.state = ESP8266_TRANSACTION_IDLE; break;
        case 7u: f.h.transaction.state = ESP8266_TRANSACTION_TERMINAL; break;
        case 8u: f.h.transaction.phase_deadline_valid = false; break;
        default: f.h.transaction.overall_deadline_valid = false; break;
        }
        unchanged_stop(&f, NOW, i ? ESP8266_ERROR_INVALID_STATE : ESP8266_ERROR_NOT_INITIALIZED);
    }
}

static void set_idle(fixture_t *f, bool pending)
{
    f->h.terminal = (esp8266_terminal_mailbox_t){0};
    f->h.transaction = (esp8266_transaction_context_t){0};
    if (pending) {
        f->h.terminal.state = ESP8266_MAILBOX_PENDING;
        f->h.terminal.result.transaction_id = 42u;
        f->h.terminal.result.session_id = 7u;
        f->h.terminal.result.outcome = ESP8266_OUTCOME_SUCCEEDED;
        f->h.transaction.state = ESP8266_TRANSACTION_TERMINAL;
    }
}

static void test_unclaimed(void)
{
    for (unsigned int pending = 0u; pending < 2u; ++pending) {
        for (unsigned int k = 0u; k <= (unsigned int)ESP8266_RESPONSE_MALFORMED; ++k) {
            fixture_t f;
            setup(&f);
            set_idle(&f, pending != 0u);
            f.h.tx_quiescence_required = pending != 0u;
            f.h.parser.chunk_offset = 1u;
            f.h.parser.chunk_length = 4u;
            const esp8266_response_result_t r = {.kind = (esp8266_response_kind_t)k};
            unsigned char before[sizeof(f)];
            memcpy(before, &f, sizeof(f));
            const bool urc = k == ESP8266_RESPONSE_READY || k == ESP8266_RESPONSE_RESTART ||
                k == ESP8266_RESPONSE_AP_STATION || k == ESP8266_RESPONSE_SERVER_FULL ||
                (k >= ESP8266_RESPONSE_WIFI_CONNECTED && k <= ESP8266_RESPONSE_CLOSED);
            const esp8266_status_t status = esp8266_transaction_unclaimed_line(&f.h, &r, NOW);
            if (urc) {
                assert(status == ESP8266_ERROR_INVALID_ARG && !memcmp(before, &f, sizeof(f)));
                continue;
            }
            assert(status == ESP8266_ERROR_PROTOCOL && !f.h.synchronized);
            assert(f.h.state == ESP8266_STATE_UNSYNCHRONIZED && f.h.parser.state == ESP8266_PARSER_LOST);
            assert(!f.h.parser.chunk_offset && !f.h.parser.chunk_length);
            assert(f.h.tx_quiescence_required == (pending != 0u));
            assert(f.h.session_id == 7u && f.h.fault.status == ESP8266_ERROR_UART);
            assert(f.h.terminal.state == (pending ? ESP8266_MAILBOX_PENDING : ESP8266_MAILBOX_EMPTY));
            assert(f.h.terminal.result.transaction_id == (pending ? 42u : 0u));
            assert(f.h.terminal.result.outcome == (pending ? ESP8266_OUTCOME_SUCCEEDED : ESP8266_OUTCOME_UNKNOWN));
            assert(!f.writes && !f.reads && !f.clocks && !f.idle_calls);
            assert(esp8266_transaction_unclaimed_line(&f.h, &r, NOW) == ESP8266_ERROR_INVALID_STATE);
        }
    }
}

#if ESP8266_ENABLE_CUSTOM_AT
static void prepare_admission(fixture_t *f)
{
    setup(f);
    set_idle(f, false);
    f->h.config.features = ESP8266_FEATURE_CUSTOM_AT;
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE;
    f->h.firmware_caps = (esp8266_firmware_caps_t){caps, caps};
    f->h.config.timeouts = (esp8266_timeout_config_t){.tx_ms = 5u, .command_ms = 9u, .overall_ms = 20u};
}

static void test_actual_cancel(void)
{
    for (unsigned int mode = 0u; mode < 4u; ++mode) {
        fixture_t f;
        prepare_admission(&f);
        esp8266_handle_t *h = &f.h;
        const esp8266_command_t cmd = {.command = {(const uint8_t *)"AT", 2u}};
        esp8266_transaction_id_t id;
        assert(esp8266_submit(h, &cmd, &id) == ESP8266_PENDING && id == 43u);
        f.next_tx = (esp8266_tx_result_t){mode == 3u ? 2u : 0u,
            mode == 0u ? ESP8266_IO_BUSY : ESP8266_IO_OK};
        const esp8266_io_tx_result_t tx = esp8266_transaction_command_step(h, NOW, 2u);
        assert(tx.status == (mode == 3u ? ESP8266_OK : ESP8266_ERROR_BUSY));
        assert(esp8266_cancel(h, id) == ESP8266_PENDING);
        if (mode) {
            assert(h->terminal.state == ESP8266_MAILBOX_RESERVED && h->transaction.cancel_requested);
            const esp8266_time_t observed = mode == 2u ? h->transaction.phase_deadline_ms : NOW;
            assert(esp8266_transaction_stop_step(h, observed) == ESP8266_OK);
            assert(esp8266_io_rx(h, sizeof(f.chunk)).status == ESP8266_ERROR_SYNC_LOST);
            assert(f.backend_offset == 0u && f.reads == 1u);
            const esp8266_dispatch_input_t in = {.now = observed, .frame_ms = 10u, .max_bytes = 8u};
            assert(esp8266_parser_dispatch(&h->parser, &h->config.workspace, &in).status ==
                ESP8266_ERROR_SYNC_LOST);
        }
        esp8266_transaction_result_t result;
        assert(esp8266_take_result(h, &result) == ESP8266_OK && result.transaction_id == id);
        assert(result.status == (mode == 2u ? ESP8266_ERROR_TIMEOUT : ESP8266_ERROR_CANCELED));
        assert(result.outcome == (mode ? ESP8266_OUTCOME_UNKNOWN : ESP8266_OUTCOME_NOT_EXECUTED));
        assert(esp8266_io_tx_quiesce(h) == ESP8266_OK && !h->tx_quiescence_required);
        assert(esp8266_submit(h, &cmd, &id) == (mode ? ESP8266_ERROR_INVALID_STATE : ESP8266_PENDING));
    }
}

/* Actual parser sees an unclaimed terminal token while mailbox is pending or consumed. */
static void test_actual_late_line(void)
{
    for (unsigned int pending = 0u; pending < 2u; ++pending) {
        fixture_t f;
        prepare_admission(&f);
        esp8266_handle_t *h = &f.h;
        const esp8266_command_t cmd = {.command = {(const uint8_t *)"AT", 2u}};
        esp8266_transaction_id_t id;
        assert(esp8266_submit(h, &cmd, &id) == ESP8266_PENDING);
        f.next_tx = (esp8266_tx_result_t){4u, ESP8266_IO_OK};
        assert(esp8266_transaction_command_step(h, NOW, 4u).accepted == 4u);
        const esp8266_response_result_t success = {.kind = ESP8266_RESPONSE_OK};
        const esp8266_transaction_decision_t d = esp8266_transaction_response(h, &success, NOW);
        assert(d.status == ESP8266_OK && esp8266_transaction_publish(h, &d, NOW) == ESP8266_OK);
        esp8266_transaction_result_t result;
        if (!pending) {
            assert(esp8266_take_result(h, &result) == ESP8266_OK);
        }
        assert(esp8266_io_tx_quiesce(h) == ESP8266_OK);
        assert(esp8266_io_rx(h, sizeof(f.chunk)).count == 4u);
        const esp8266_dispatch_input_t in = {.now = NOW, .frame_ms = 10u, .max_bytes = 8u};
        const esp8266_response_policy_t policy = {.grammar = profile.grammar};
        unsigned int lines = 0u;
        while (h->parser.chunk_offset < h->parser.chunk_length) {
            const esp8266_dispatch_result_t token = esp8266_parser_dispatch(&h->parser, &h->config.workspace, &in);
            assert(token.status == ESP8266_OK);
            if (token.kind == ESP8266_PARSE_LINE) {
                const esp8266_response_result_t r = esp8266_response_classify(&token.bytes, &policy);
                assert(r.kind == ESP8266_RESPONSE_OK);
                assert(esp8266_transaction_unclaimed_line(h, &r, NOW) == ESP8266_ERROR_PROTOCOL);
                ++lines;
            }
        }
        assert(lines == 1u);
        if (pending) {
            assert(esp8266_take_result(h, &result) == ESP8266_OK);
        }
        assert(result.outcome == ESP8266_OUTCOME_SUCCEEDED && result.transaction_id == id);
        assert(esp8266_submit(h, &cmd, &id) == ESP8266_ERROR_INVALID_STATE);
    }
}
#endif

int main(void)
{
    test_stop_matrix();
    test_stop_rejections();
    test_unclaimed();
#if ESP8266_ENABLE_CUSTOM_AT
    test_actual_cancel();
    test_actual_late_line();
    puts("T07 actual Submit/TX/cancel/late RX chains: 6 PASS");
#endif
    puts("T07 PASS: 180 stop combinations, 11 rejection cases, 38 unclaimed token cases");
    return 0;
}
