/** @file test_transaction.c
 * @brief T03 standard command execution and completion qualification.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp8266_transaction.h"
#include "esp8266_parser.h"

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
    .limits = {.max_command_length = 256u}, .family = ESP8266_FIRMWARE_ESP_AT,
    .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};

typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    uint8_t command[8];
    uint8_t captured[8];
    esp8266_tx_result_t next;
    size_t calls;
    size_t count;
    size_t offered;
} fixture_t;

static esp8266_tx_result_t write_tx(void *context, const uint8_t *source, size_t length)
{
    fixture_t *f = context;
    ++f->calls;
    f->offered = length;
    assert(source == f->command + f->handle.transaction.command_offset);
    assert(length <= 4u - f->handle.transaction.command_offset);
    assert(f->handle.transaction.wire_exposed && f->handle.tx_quiescence_required);
    if (f->next.accepted <= length) {
        memcpy(f->captured + f->count, source, f->next.accepted);
        f->count += f->next.accepted;
    }
    return f->next;
}

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    memcpy(f->command, "AT\r\n", 4u);
    f->port.context = f;
    f->port.required.write_tx = write_tx;
    esp8266_handle_t *h = &f->handle;
    h->port = &f->port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 5u;
    h->terminal.state = ESP8266_MAILBOX_RESERVED;
    h->config.workspace.command = (esp8266_buffer_t){f->command, sizeof(f->command)};
    h->transaction = (esp8266_transaction_context_t){
        .command = {.command = {f->command, 2u}, .options = {.response_timeout_ms = 9u}},
        .command_length = 4u, .id = 1u, .session_id = 5u,
        .state = ESP8266_TRANSACTION_COMMAND_TX,
        .phase_deadline_ms = NOW + UINT32_C(5), .overall_deadline_ms = NOW + UINT32_C(20),
        .phase_deadline_valid = true, .overall_deadline_valid = true
    };
}

static void test_tx_matrix(void)
{
    for (size_t budget = 0u; budget <= 5u; ++budget) {
        for (size_t accepted = 0u; accepted <= 5u; ++accepted) {
            for (unsigned int status = 0u; status < 4u; ++status) {
                fixture_t f;
                setup(&f);
                f.next = (esp8266_tx_result_t){accepted, (esp8266_io_status_t)status};
                const size_t offered = budget < 4u ? budget : 4u;
                const bool valid = accepted <= offered && status < 3u &&
                    (status != ESP8266_IO_BUSY || !accepted);
                const size_t expected = offered && valid ? accepted : 0u;
                const esp8266_io_tx_result_t r = esp8266_transaction_command_step(
                    &f.handle, NOW, budget
                );
                const esp8266_status_t want = !offered ? ESP8266_ERROR_NO_DATA :
                    !valid ? ESP8266_ERROR_PORT : status == ESP8266_IO_ERROR ?
                    ESP8266_ERROR_UART : accepted ? ESP8266_OK : ESP8266_ERROR_BUSY;
                assert(r.status == want && r.accepted == expected);
                assert(f.calls == (offered ? 1u : 0u) && f.offered == offered);
                const esp8266_transaction_context_t *t = &f.handle.transaction;
                assert(t->command_offset == expected);
                const bool complete = want == ESP8266_OK && expected == 4u;
                assert(t->state == (complete ? ESP8266_TRANSACTION_WAIT_RESPONSE :
                    ESP8266_TRANSACTION_COMMAND_TX));
                assert(t->phase_deadline_ms == NOW + (complete ? UINT32_C(9) : UINT32_C(5)));
                assert(t->overall_deadline_ms == NOW + UINT32_C(20));
                assert(f.handle.terminal.state == ESP8266_MAILBOX_RESERVED);
                const bool exposed = offered && !(status == ESP8266_IO_BUSY && !accepted);
                assert(t->wire_exposed == exposed && f.handle.tx_quiescence_required == exposed);
            }
        }
    }
}

static void test_partial(void)
{
    fixture_t f;
    setup(&f);
    for (size_t i = 0u; i < 4u; ++i) {
        f.next = (esp8266_tx_result_t){0u, ESP8266_IO_BUSY};
        assert(esp8266_transaction_command_step(&f.handle, NOW, 1u).status ==
            ESP8266_ERROR_BUSY);
        assert(f.handle.transaction.command_offset == i);
        assert(f.handle.transaction.wire_exposed == (i != 0u));
        f.next = (esp8266_tx_result_t){1u, ESP8266_IO_OK};
        assert(esp8266_transaction_command_step(&f.handle, NOW, 1u).accepted == 1u);
    }
    assert(f.count == 4u && !memcmp(f.captured, "AT\r\n", 4u));
    assert(f.handle.transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);
    assert(esp8266_transaction_command_step(&f.handle, NOW, 1u).status ==
        ESP8266_ERROR_INVALID_STATE);
    assert(f.calls == 8u);
}

static void test_rejections(void)
{
    for (unsigned int i = 0u; i < 16u; ++i) {
        fixture_t f;
        setup(&f);
        esp8266_handle_t *h = &f.handle;
        esp8266_time_t now = NOW;
        esp8266_status_t expected = ESP8266_ERROR_INVALID_STATE;
        switch (i) {
        case 0u: h->terminal.state = ESP8266_MAILBOX_PENDING; break;
        case 1u: h->transaction.session_id = 6u; expected = ESP8266_ERROR_SYNC_LOST; break;
        case 2u: h->transaction.cancel_requested = true; expected = ESP8266_ERROR_CANCELED; break;
        case 3u: now = h->transaction.phase_deadline_ms; expected = ESP8266_ERROR_TIMEOUT; break;
        case 4u: h->transaction.overall_deadline_ms = now; expected = ESP8266_ERROR_TIMEOUT; break;
        case 5u: h->parser.state = ESP8266_PARSER_LOST; expected = ESP8266_ERROR_SYNC_LOST; break;
        case 6u: h->parser.cr_pending = true; expected = ESP8266_ERROR_BUSY; break;
        case 7u: h->parser.chunk_length = 1u; expected = ESP8266_ERROR_BUSY; break;
        case 8u: h->transaction.command_offset = 5u; break;
        case 9u: h->transaction.command_length = 9u; break;
        case 10u: h->transaction.command.options.response_timeout_ms = 0u; break;
        case 11u: h->transaction.command.completion = ESP8266_COMPLETION_PROMPT_SEND;
            expected = ESP8266_ERROR_UNSUPPORTED; break;
        case 12u: h->fault.latched = true; expected = ESP8266_ERROR_SYNC_LOST; break;
        case 13u: h->transaction.phase_deadline_valid = false; break;
        case 14u: f.command[3] = 0u; break;
        default: h->profile = NULL; expected = ESP8266_ERROR_UNSUPPORTED; break;
        }
        assert(esp8266_transaction_command_step(h, now, 4u).status == expected);
        assert(!f.calls && !h->tx_quiescence_required && !h->transaction.wire_exposed);
    }
}

static void test_response(void)
{
    fixture_t f;
    setup(&f);
    f.next = (esp8266_tx_result_t){4u, ESP8266_IO_OK};
    esp8266_response_result_t r = {.kind = ESP8266_RESPONSE_OK};
    assert(esp8266_transaction_response(&f.handle, &r, NOW).status ==
        ESP8266_ERROR_INVALID_STATE);
    assert(esp8266_transaction_command_step(&f.handle, NOW, 4u).status == ESP8266_OK);
    for (unsigned int k = 0u; k <= (unsigned int)ESP8266_RESPONSE_MALFORMED + 1u; ++k) {
        r.kind = (esp8266_response_kind_t)k;
        r.error_code = k == ESP8266_RESPONSE_ERROR_CODE ? UINT32_C(0x01090000) : 0u;
        const esp8266_transaction_decision_t d = esp8266_transaction_response(&f.handle, &r, NOW);
        if (k == ESP8266_RESPONSE_OK) {
            assert(d.status == ESP8266_OK && d.outcome == ESP8266_OUTCOME_SUCCEEDED);
        } else if (k == ESP8266_RESPONSE_ERROR || k == ESP8266_RESPONSE_FAIL) {
            assert(d.status == ESP8266_ERROR_FIRMWARE && d.outcome == ESP8266_OUTCOME_FAILED);
        } else {
            assert(d.outcome == ESP8266_OUTCOME_UNKNOWN);
            if (k == ESP8266_RESPONSE_READY || k == ESP8266_RESPONSE_RESTART) {
                assert(d.status == ESP8266_ERROR_SYNC_LOST);
            } else if (k == ESP8266_RESPONSE_INFORMATION || k == ESP8266_RESPONSE_ERROR_CODE ||
                (k >= ESP8266_RESPONSE_WIFI_CONNECTED && k <= ESP8266_RESPONSE_CLOSED)) {
                assert(d.status == ESP8266_PENDING);
            } else {
                assert(d.status == ESP8266_ERROR_PROTOCOL);
            }
        }
    }
    r.kind = ESP8266_RESPONSE_OK;
    /* A complete LINE may leave retained bytes; only TX must wait for them. */
    f.handle.parser.chunk_length = 1u;
    assert(esp8266_transaction_response(&f.handle, &r, NOW).status == ESP8266_OK);
    f.handle.parser.cr_pending = true;
    assert(esp8266_transaction_response(&f.handle, &r, NOW).status == ESP8266_ERROR_INVALID_STATE);
    f.handle.parser.cr_pending = false;
    assert(esp8266_transaction_response(&f.handle, &r, NOW + UINT32_C(9)).status ==
        ESP8266_ERROR_TIMEOUT);
    f.handle.transaction.cancel_requested = true;
    assert(esp8266_transaction_response(&f.handle, &r, NOW).status == ESP8266_ERROR_CANCELED);
    assert(f.handle.terminal.state == ESP8266_MAILBOX_RESERVED);
    assert(f.handle.transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);
    assert(f.handle.tx_quiescence_required && f.handle.transaction.wire_exposed);
}

#if ESP8266_ENABLE_CUSTOM_AT
static esp8266_time_t clock_now(void *context)
{
    (void)context;
    return NOW;
}

/* Exercise actual admission, staged TX, framing, classification and qualification. */
static void test_admission_chain(void)
{
    fixture_t f;
    setup(&f);
    esp8266_handle_t *h = &f.handle;
    uint8_t line[16], rx[] = "\r\nOK\r\n";
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE;
    h->terminal = (esp8266_terminal_mailbox_t){0};
    h->transaction = (esp8266_transaction_context_t){0};
    h->next_transaction_id = 1u;
    h->firmware_caps = (esp8266_firmware_caps_t){caps, caps};
    h->config.features = ESP8266_FEATURE_CUSTOM_AT;
    h->config.workspace.line = (esp8266_buffer_t){line, sizeof(line)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){rx, sizeof(rx)};
    h->config.timeouts = (esp8266_timeout_config_t){
        .tx_ms = 5u, .command_ms = 9u, .overall_ms = 20u
    };
    f.port.required.now_ms = clock_now;
    const esp8266_command_t command = {.command = {(const uint8_t *)"AT", 2u}};
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(h, &command, &id) == ESP8266_PENDING && id == 1u);
    f.next = (esp8266_tx_result_t){4u, ESP8266_IO_OK};
    assert(esp8266_transaction_command_step(h, NOW, 4u).accepted == 4u);
    assert(!memcmp(f.captured, "AT\r\n", 4u));
    h->parser.chunk_length = sizeof(rx) - 1u;
    const esp8266_dispatch_input_t input = {.now = NOW, .frame_ms = 10u, .max_bytes = 1u};
    const esp8266_response_policy_t policy = {.grammar = profile.grammar};
    unsigned int lines = 0u;
    while (h->parser.chunk_offset < h->parser.chunk_length) {
        const esp8266_dispatch_result_t token = esp8266_parser_dispatch(
            &h->parser, &h->config.workspace, &input
        );
        assert(token.status == ESP8266_OK && token.consumed == 1u);
        if (token.kind == ESP8266_PARSE_LINE) {
            ++lines;
            const esp8266_response_result_t r = esp8266_response_classify(&token.bytes, &policy);
            const esp8266_transaction_decision_t d = esp8266_transaction_response(h, &r, NOW);
            assert(d.status == ESP8266_OK && d.outcome == ESP8266_OUTCOME_SUCCEEDED);
        }
    }
    assert(lines == 1u && h->terminal.state == ESP8266_MAILBOX_RESERVED);
    puts("T03 actual submit -> TX -> parser -> classifier -> candidate PASS");
}
#endif

int main(void)
{
    test_tx_matrix();
    test_partial();
    test_rejections();
    test_response();
#if ESP8266_ENABLE_CUSTOM_AT
    test_admission_chain();
#endif
    puts("T03 PASS: 144 TX combinations, 16 rejection cases, partial TX and response decisions");
    return 0;
}
