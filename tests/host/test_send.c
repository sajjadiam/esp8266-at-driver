/** @file test_send.c
 * @brief T04 normal-mode send execution with synthetic READY and fake backend.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp8266_transaction.h"
#include "esp8266_parser.h"

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
#define NOW (UINT32_MAX - UINT32_C(2))
#define CAPS (ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE | ESP8266_FW_TCP_CLIENT | \
              ESP8266_FW_TLS_CLIENT | ESP8266_FW_MULTI_CONNECTION)
static const uint8_t payload[] = {0u, '>', '\r', '\n', 0xffu, 'O', 'K'};
static const char *const stems[ESP8266_CMD_COUNT] = {[ESP8266_CMD_CIPSEND] = "AT+CIPSEND"};
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_CIPSEND][ESP8266_AT_SET] = {.supported = true,
        .effects = ESP8266_AT_EFFECT_NETWORK, .completion = ESP8266_COMPLETION_PROMPT_SEND}
};
static const esp8266_profile_t profile = {
    .commands = {stems, ESP8266_CMD_COUNT}, .rules = rules, .rule_count = ESP8266_CMD_COUNT,
    .limits = {.max_command_length = 256u, .max_send_length = 2048u, .max_connections = 5u},
    .family = ESP8266_FIRMWARE_ESP_AT, .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};
typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    esp8266_connection_t links[2];
    uint8_t line[64], command[32], rx[32], borrowed[sizeof(payload)], captured[64];
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    uint8_t tx[sizeof(payload)];
#endif
    size_t count, calls, limit, providers;
    esp8266_io_status_t tx_status;
    unsigned int provider_mode;
    size_t inbound_offset, inbound_length;
    uint8_t inbound[64];
    bool executor, send_fail, recv_report;
    esp8266_time_t now;
    const char *reply_override, *command_reply;
} fixture_t;

static esp8266_time_t clock_now(void *context)
{
    return ((fixture_t *)context)->now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    const size_t available = f->inbound_length - f->inbound_offset;
    const size_t n = capacity < available ? capacity : available;
    if (n) {
        memcpy(data, f->inbound + f->inbound_offset, n);
        f->inbound_offset += n;
    }
    return (esp8266_rx_result_t){n, 0u, ESP8266_IO_OK};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *source, size_t length)
{
    fixture_t *f = context;
    ++f->calls;
    assert(f->h.tx_quiescence_required && f->h.transaction.wire_exposed);
    const size_t n = f->tx_status == ESP8266_IO_BUSY ? 0u :
        (f->limit < length ? f->limit : length);
    assert(n <= sizeof(f->captured) - f->count);
    memcpy(f->captured + f->count, source, n);
    f->count += n;
    if (f->executor && n && (f->count == 16u || f->count == 16u + sizeof(payload))) {
        assert(f->inbound_offset == f->inbound_length);
        const char *reply = f->count == 16u ? "\r\nOK\r\n>" :
            (f->recv_report ?
                (f->send_fail ? "\r\nRecv 7 bytes\r\nSEND FAIL\r\n" : "\r\nRecv 7 bytes\r\nSEND OK\r\n") :
                (f->send_fail ? "\r\nSEND FAIL\r\n" : "\r\nSEND OK\r\n"));
        if (f->count == 16u && f->command_reply) {
            reply = f->command_reply;
        } else if (f->count != 16u && f->reply_override) {
            reply = f->reply_override;
        }
        f->inbound_offset = 0u;
        f->inbound_length = strlen(reply);
        assert(f->inbound_length <= sizeof(f->inbound));
        memcpy(f->inbound, reply, f->inbound_length);
    }
    return (esp8266_tx_result_t){n, f->tx_status};
}

#if ESP8266_ENABLE_TX_STREAM
static esp8266_status_t provider(void *context, uint32_t offset,
    esp8266_buffer_t *destination, size_t *written)
{
    fixture_t *f = context;
    ++f->providers;
    assert(offset == f->h.transaction.payload_offset);
    assert(destination->capacity <= sizeof(payload) - offset);
    assert(destination->capacity <= f->h.config.network.max_tx_chunk_size);
    switch (f->provider_mode) {
    case 1u: return ESP8266_ERROR_BUSY;
    case 2u: *written = destination->capacity + 1u; return ESP8266_OK;
    case 3u: return ESP8266_OK;
    case 4u: ++destination->capacity; return ESP8266_OK;
    case 5u: return ESP8266_ERROR_PORT;
    case 6u: *written = 1u; return ESP8266_ERROR_BUSY;
    case 7u: return ESP8266_PENDING;
    case 8u: return ESP8266_ERROR_NO_DATA;
    case 9u: return (esp8266_status_t)99;
    default: break;
    }
    memcpy(destination->data, payload + (size_t)offset, destination->capacity);
    *written = destination->capacity;
    return ESP8266_OK;
}
#endif

static void setup_admission(fixture_t *f, esp8266_tx_mode_t mode, bool typed)
{
    *f = (fixture_t){0};
    f->now = NOW;
    memcpy(f->borrowed, payload, sizeof(payload));
    f->limit = SIZE_MAX;
    f->port.context = f;
    f->port.required.write_tx = write_tx;
    f->port.required.read_rx = read_rx;
    f->port.required.now_ms = clock_now;
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 5u;
    h->next_transaction_id = 1u;
    h->firmware_caps = (esp8266_firmware_caps_t){CAPS, CAPS};
    h->config.features = typed ? 0u : ESP8266_FEATURE_CUSTOM_AT;
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.command = (esp8266_buffer_t){f->command, sizeof(f->command)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->rx, sizeof(f->rx)};
    h->config.timeouts = (esp8266_timeout_config_t){.tx_ms = 9u, .command_ms = 10u,
        .prompt_ms = 11u, .send_result_ms = 12u, .overall_ms = 50u, .frame_ms = 9u};
    h->config.network.connections = (esp8266_connection_storage_t){f->links, 2u};
    h->config.network.max_tx_chunk_size = 3u;
    h->network.mode = ESP8266_CONNECTION_MODE_MULTIPLE;
    h->network.table_valid = true;
    f->links[0].handle = (esp8266_connection_handle_t){5u, 42u, 1u};
    f->links[0].state = ESP8266_CONNECTION_OPEN;
    f->links[0].role = ESP8266_ROLE_CLIENT;
#if ESP8266_ENABLE_TCP
    h->config.features |= ESP8266_FEATURE_TCP;
    f->links[0].transport = ESP8266_TRANSPORT_TCP;
#else
    h->config.features |= ESP8266_FEATURE_TLS;
    f->links[0].transport = ESP8266_TRANSPORT_TLS;
#endif
    esp8266_command_t c = {.command = {(const uint8_t *)"AT+CIPSEND=1,7", sizeof("AT+CIPSEND=1,7") - 1u},
        .payload = {f->borrowed, sizeof(payload)}, .effects = ESP8266_AT_EFFECT_NETWORK,
        .completion = ESP8266_COMPLETION_PROMPT_SEND, .tx_mode = mode};
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    h->config.workspace.tx_chunk = (esp8266_buffer_t){f->tx, sizeof(f->tx)};
#endif
#if ESP8266_ENABLE_TX_COPY
    if (mode == ESP8266_TX_COPY) {
        h->config.features |= ESP8266_FEATURE_TX_COPY;
    }
#endif
#if ESP8266_ENABLE_TX_STREAM
    if (mode == ESP8266_TX_STREAM) {
        h->config.features |= ESP8266_FEATURE_TX_STREAM;
        c.payload = (esp8266_const_buffer_t){0};
        c.provider = provider;
        c.provider_context = f;
        c.stream_length = sizeof(payload);
    }
#endif
    esp8266_transaction_id_t id;
#if ESP8266_ENABLE_CUSTOM_AT
    if (!typed) {
        assert(esp8266_submit(h, &c, &id) == ESP8266_PENDING && id == 1u);
    } else
#endif
    {
        esp8266_send_request_t request = {
            .payload = c.payload, .tx_mode = c.tx_mode
#if ESP8266_ENABLE_TX_STREAM
            , .provider = c.provider, .provider_context = c.provider_context,
            .stream_length = c.stream_length
#endif
        };
        esp8266_connection_handle_t stale = f->links[0].handle;
        ++stale.generation;
        id = 99u;
        assert(esp8266_send(h, &request, &id) == ESP8266_ERROR_INVALID_ARG);
        assert(id == 99u && !f->calls && !f->providers);
        request.connection = &stale;
        assert(esp8266_send(h, &request, &id) == ESP8266_ERROR_CONNECTION_LOST);
        assert(id == 99u && !f->calls && !f->providers);
        request.connection = &f->links[0].handle;
        assert(esp8266_send(h, &request, &id) == ESP8266_PENDING && id == 1u);
        request = (esp8266_send_request_t){0};
        assert(h->transaction.target.generation == f->links[0].handle.generation);
    }
    assert(!f->providers && !f->calls);
}

static void setup(fixture_t *f, esp8266_tx_mode_t mode)
{
    setup_admission(f, mode, !ESP8266_ENABLE_CUSTOM_AT);
}

static esp8266_transaction_decision_t response(fixture_t *f, esp8266_response_kind_t kind)
{
    const esp8266_response_result_t r = {.kind = kind};
    return esp8266_transaction_send_response(&f->h, &r, NOW);
}

/* Feed actual preliminary OK and prompt through P08 and T02. */
static void prompt_chain(fixture_t *f)
{
    esp8266_handle_t *h = &f->h;
    assert(!esp8266_transaction_prompt_expected(h, NOW));
    while (h->transaction.state == ESP8266_TRANSACTION_COMMAND_TX) {
        assert(esp8266_transaction_command_step(h, NOW, 3u).status == ESP8266_OK);
    }
    assert(f->count == 16u && !memcmp(f->captured, "AT+CIPSEND=1,7\r\n", 16u));
    assert(h->transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);
    assert(h->transaction.phase_deadline_ms == NOW + UINT32_C(10));
    assert(!esp8266_transaction_prompt_expected(h, NOW));
    assert(esp8266_transaction_prompt(h, NOW) == ESP8266_ERROR_INVALID_STATE);
    assert(response(f, ESP8266_RESPONSE_SEND_OK).status == ESP8266_ERROR_PROTOCOL);
    memcpy(f->rx, "\r\nOK\r\n>", 7u);
    h->parser.chunk_length = 7u;
    esp8266_dispatch_input_t input = {.now = NOW, .frame_ms = 9u, .max_bytes = 1u};
    const esp8266_response_policy_t policy = {.grammar = profile.grammar};
    while (h->parser.chunk_offset < h->parser.chunk_length) {
        input.prompt_expected = esp8266_transaction_prompt_expected(h, NOW);
        const esp8266_dispatch_result_t token = esp8266_parser_dispatch(&h->parser,
            &h->config.workspace, &input);
        assert(token.status == ESP8266_OK);
        if (token.kind == ESP8266_PARSE_LINE) {
            const esp8266_response_result_t r = esp8266_response_classify(&token.bytes, &policy);
            assert(esp8266_transaction_send_response(h, &r, NOW).status == ESP8266_PENDING);
            assert(h->transaction.state == ESP8266_TRANSACTION_WAIT_PROMPT);
            assert(h->transaction.phase_deadline_ms == NOW + UINT32_C(11));
        } else if (token.kind == ESP8266_PARSE_PROMPT) {
            assert(esp8266_transaction_prompt(h, NOW) == ESP8266_OK);
        }
    }
    assert(h->transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX);
    assert(h->transaction.phase_deadline_ms == NOW + UINT32_C(9));
    assert(!esp8266_transaction_prompt_expected(h, NOW));
    assert(esp8266_transaction_prompt(h, NOW) == ESP8266_ERROR_INVALID_STATE);
    assert(response(f, ESP8266_RESPONSE_SEND_OK).status == ESP8266_ERROR_PROTOCOL);
}

static void test_modes(esp8266_tx_mode_t mode)
{
    for (size_t budget = 1u; budget <= 5u; ++budget) {
        for (size_t accepted = 1u; accepted <= 4u; ++accepted) {
            fixture_t f;
            setup(&f, mode);
            if (mode == ESP8266_TX_COPY) {
                memset(f.borrowed, 0x55, sizeof(f.borrowed));
            }
            prompt_chain(&f);
            f.limit = accepted;
            unsigned int iterations = 0u;
            while (f.h.transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX) {
                assert(++iterations < 30u);
                const size_t before_calls = f.calls, before_providers = f.providers;
                const uint32_t before = f.h.transaction.payload_offset;
                const esp8266_io_tx_result_t r = esp8266_transaction_payload_step(&f.h, NOW, budget);
                assert(r.status == ESP8266_OK || r.status == ESP8266_PENDING);
                assert(f.calls - before_calls + f.providers - before_providers == 1u);
                assert(r.accepted <= budget && r.accepted <= 3u);
                assert(f.h.transaction.payload_offset == before + r.accepted);
            }
            assert(f.h.transaction.state == ESP8266_TRANSACTION_WAIT_SEND_RESULT);
            assert(f.count == 16u + sizeof(payload));
            assert(!memcmp(f.captured + 16u, payload, sizeof(payload)));
            assert(f.h.transaction.phase_deadline_ms == NOW + UINT32_C(12));
            assert(f.h.transaction.overall_deadline_ms == NOW + UINT32_C(50));
            const esp8266_transaction_decision_t d = response(&f, ESP8266_RESPONSE_SEND_OK);
            assert(d.status == ESP8266_OK && d.outcome == ESP8266_OUTCOME_SUCCEEDED);
            assert(response(&f, ESP8266_RESPONSE_SEND_FAIL).status == ESP8266_ERROR_SEND_FAILED);
            assert(response(&f, ESP8266_RESPONSE_OK).status == ESP8266_ERROR_PROTOCOL);
            assert(f.h.terminal.state == ESP8266_MAILBOX_RESERVED && f.h.tx_quiescence_required);
        }
    }
}

/* End-to-end public submit/process/take_result on qualified synthetic link.
 * No direct prompt or transaction primitive invocation in these cases. */
static void test_executor(esp8266_tx_mode_t mode)
{
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            for (unsigned int fail = 0u; fail < 4u; ++fail) {
                fixture_t f;
                setup_admission(&f, mode, true);
                f.executor = true;
                f.send_fail = (fail & 1u) != 0u;
                f.recv_report = (fail & 2u) != 0u;
                f.limit = 2u;
                if (mode == ESP8266_TX_COPY) {
                    memset(f.borrowed, 0x55, sizeof(f.borrowed));
                }
                const esp8266_budget_t budget = {rx, tx, 1u, 0u};
                for (unsigned int i = 0u; i < 100u && f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
                    esp8266_work_t work = {0};
                    const size_t count = f.count, calls = f.calls, providers = f.providers;
                    const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
                    assert(status == ESP8266_OK || status == ESP8266_PENDING);
                    assert(work.rx_bytes <= rx && work.tx_bytes <= tx &&
                           work.tx_bytes == f.count - count && work.transitions == 1u && !work.events);
                    assert(f.calls - calls + f.providers - providers <= 1u);
                }
                assert(f.h.terminal.state == ESP8266_MAILBOX_PENDING);
                assert(f.count == 16u + sizeof(payload) &&
                       !memcmp(f.captured, "AT+CIPSEND=1,7\r\n", 16u) &&
                       !memcmp(f.captured + 16u, payload, sizeof(payload)));
                esp8266_transaction_result_t result;
                assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
                assert(result.transaction_id == 1u && result.session_id == 5u);
                assert(result.status == (f.send_fail ? ESP8266_ERROR_SEND_FAILED : ESP8266_OK));
                assert(result.outcome == (f.send_fail ? ESP8266_OUTCOME_FAILED : ESP8266_OUTCOME_SUCCEEDED));
                assert(result.bytes_accepted == sizeof(payload));
                assert(result.bytes_confirmed_valid == !f.send_fail);
                assert(result.bytes_confirmed == (f.send_fail ? 0u : sizeof(payload)));
                assert(f.h.synchronized == !f.send_fail);
                assert(esp8266_take_result(&f.h, &result) == ESP8266_ERROR_NO_DATA);
            }
        }
    }
}

static void test_recv_contract(void)
{
    fixture_t f;
    setup(&f, ESP8266_TX_BORROWED);
    const esp8266_response_result_t receipt = {
        .kind = ESP8266_RESPONSE_RECV_BYTES, .recv_bytes = sizeof(payload)
    };
    prompt_chain(&f);
    assert(esp8266_transaction_send_response(&f.h, &receipt, NOW).status == ESP8266_ERROR_PROTOCOL);
    while (f.h.transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX) {
        assert(esp8266_transaction_payload_step(&f.h, NOW, 3u).status == ESP8266_OK);
    }
    esp8266_response_result_t bad = receipt;
    --bad.recv_bytes;
    assert(esp8266_transaction_send_response(&f.h, &bad, NOW).status == ESP8266_ERROR_PROTOCOL);
    bad.recv_bytes += 2u;
    assert(esp8266_transaction_send_response(&f.h, &bad, NOW).status == ESP8266_ERROR_PROTOCOL);
    const esp8266_time_t deadline = f.h.transaction.phase_deadline_ms;
    const esp8266_time_t overall = f.h.transaction.overall_deadline_ms;
    assert(esp8266_transaction_send_response(&f.h, &receipt, NOW).status == ESP8266_PENDING);
    assert(f.h.transaction.recv_seen && f.h.terminal.state == ESP8266_MAILBOX_RESERVED);
    assert(f.h.transaction.phase_deadline_ms == deadline && f.h.transaction.overall_deadline_ms == overall);
    assert(esp8266_transaction_send_response(&f.h, &receipt, NOW).status == ESP8266_ERROR_PROTOCOL);
    assert(response(&f, ESP8266_RESPONSE_SEND_OK).status == ESP8266_OK);
}

/* Drive real public admission and executor through negative receipts and silence.
 * The fake clock is held during fragmented RX and advanced only at expiry. */
static void test_recv_executor_faults(void)
{
    static const char *const replies[] = {
        "\r\nRecv 6 bytes\r\n",
        "\r\nRecv 8 bytes\r\n",
        "\r\nRecv 4294967296 bytes\r\n",
        "\r\nRecv 7 byte\r\n",
        "\r\nRecv 7 bytes\r\nRecv 7 bytes\r\n",
        "\r\nRecv 7 bytes\r\n"
    };
    for (size_t rx = 1u; rx <= 20u; ++rx) {
        for (size_t i = 0u; i < sizeof(replies) / sizeof(replies[0]); ++i) {
            fixture_t f;
            setup_admission(&f, ESP8266_TX_BORROWED, true);
            f.executor = true;
            f.reply_override = replies[i];
            const esp8266_budget_t budget = {rx, 4u, 1u, 0u};
            const bool silence = i == sizeof(replies) / sizeof(replies[0]) - 1u;
            for (unsigned int step = 0u; step < 160u &&
                    f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++step) {
                esp8266_work_t work;
                const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
                assert(status == ESP8266_OK || status == ESP8266_PENDING ||
                    (!silence && status == ESP8266_ERROR_PROTOCOL));
                if (silence && f.h.transaction.recv_seen) {
                    break;
                }
            }
            if (silence) {
                assert(f.h.transaction.recv_seen && f.h.terminal.state == ESP8266_MAILBOX_RESERVED);
                assert(f.h.transaction.phase_deadline_ms == NOW + UINT32_C(12));
                f.now = f.h.transaction.phase_deadline_ms;
                esp8266_work_t work;
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_OK);
            }
            esp8266_transaction_result_t result;
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.transaction_id == 1u && result.session_id == 5u);
            assert(result.status == (silence ? ESP8266_ERROR_TIMEOUT : ESP8266_ERROR_PROTOCOL));
            assert(result.outcome == ESP8266_OUTCOME_UNKNOWN && !result.bytes_confirmed_valid);
            assert(result.bytes_accepted == sizeof(payload) && !f.h.synchronized);
            assert(f.count == 16u + sizeof(payload));
            const esp8266_send_request_t request = {
                .connection = &f.links[0].handle,
                .payload = {f.borrowed, sizeof(payload)}, .tx_mode = ESP8266_TX_BORROWED
            };
            esp8266_transaction_id_t id = 99u;
            assert(esp8266_send(&f.h, &request, &id) != ESP8266_PENDING);
            assert(id == 99u);
            const size_t calls = f.calls;
            esp8266_work_t work;
            (void)esp8266_process(&f.h, &budget, &work);
            assert(f.calls == calls && f.count == 16u + sizeof(payload));
            assert(esp8266_take_result(&f.h, &result) == ESP8266_ERROR_NO_DATA);
        }
    }
}

/* A receipt cannot own an idle mailbox or a send before its prompt. */
static void test_recv_unowned(void)
{
    for (unsigned int active = 0u; active < 2u; ++active) {
        fixture_t f;
        setup_admission(&f, ESP8266_TX_BORROWED, true);
        if (!active) {
            assert(esp8266_cancel(&f.h, 1u) == ESP8266_PENDING);
            esp8266_transaction_result_t result;
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.status == ESP8266_ERROR_CANCELED &&
                result.outcome == ESP8266_OUTCOME_NOT_EXECUTED);
        }
        const char line[] = "Recv 7 bytes\r\n";
        memcpy(f.inbound, line, sizeof(line) - 1u);
        f.inbound_length = sizeof(line) - 1u;
        const esp8266_budget_t budget = {32u, 4u, 1u, 0u};
        esp8266_work_t work;
        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_ERROR_PROTOCOL);
        assert(f.h.state == ESP8266_STATE_FAULT && !f.h.synchronized && !f.count);
    }
}

/* Admission is pure: temporary boundaries leave identity and storage untouched.
 * Invalid parser/session state must not be disguised as BUSY. */
static void test_send_admission_boundary(void)
{
    for (unsigned int i = 0u; i < 10u; ++i) {
        fixture_t f;
        setup_admission(&f, ESP8266_TX_BORROWED, true);
        assert(esp8266_cancel(&f.h, 1u) == ESP8266_PENDING);
        esp8266_transaction_result_t result;
        assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
        esp8266_status_t expected = ESP8266_ERROR_BUSY;
        switch (i) {
        case 0u: f.h.parser.line_length = 1u; break;
        case 1u: f.h.parser.cr_pending = true; break;
        case 2u: f.h.parser.chunk_length = 1u; break;
        case 3u:
            f.h.parser.state = ESP8266_PARSER_HEADER;
            f.h.parser.frame_deadline_valid = true;
            break;
        case 4u: f.h.parser.state = ESP8266_PARSER_LOST;
            expected = ESP8266_ERROR_INVALID_STATE; break;
        case 5u: f.h.parser.chunk_offset = 1u;
            expected = ESP8266_ERROR_INVALID_STATE; break;
        case 6u: f.h.tx_quiescence_required = true;
            expected = ESP8266_ERROR_INVALID_STATE; break;
        case 7u: f.h.synchronized = false;
            expected = ESP8266_ERROR_INVALID_STATE; break;
        case 8u: f.h.fault.latched = true;
            expected = ESP8266_ERROR_INVALID_STATE; break;
        default: f.h.parser.line_length = 1u;
            ++f.links[0].handle.generation;
            expected = ESP8266_ERROR_CONNECTION_LOST; break;
        }
        esp8266_connection_handle_t peer = f.links[0].handle;
        if (i == 9u) {
            --peer.generation;
        }
        const esp8266_send_request_t request = {
            .connection = &peer,
            .payload = {f.borrowed, sizeof(payload)}, .tx_mode = ESP8266_TX_BORROWED
        };
        esp8266_transaction_id_t id = 99u;
        assert(esp8266_send(&f.h, &request, &id) == expected);
        assert(id == 99u && f.h.next_transaction_id == 2u && !f.calls);
        assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
    }
}

/* Reproduce the hardware COMMAND_TX stall, including CR before LF.
 * A byte-at-a-time port accepts the command; the peer returns its accepted
 * prefix before the rest of the command can be sent. */
static void test_partial_command_echo(void)
{
    static const char command[] = "AT+CIPSEND=0,2\r\n";
    for (size_t split = 1u; split < sizeof(command) - 1u; ++split) {
        for (size_t rx = 1u; rx <= 16u; rx *= 2u) {
            fixture_t f;
            setup_admission(&f, ESP8266_TX_BORROWED, true);
            assert(esp8266_cancel(&f.h, 1u) == ESP8266_PENDING);
            esp8266_transaction_result_t result;
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            f.links[0].handle.link_id = 0u;
            const esp8266_send_request_t request = {
                .connection = &f.links[0].handle,
                .payload = {f.borrowed, 2u}, .tx_mode = ESP8266_TX_BORROWED
            };
            esp8266_transaction_id_t id = 0u;
            assert(esp8266_send(&f.h, &request, &id) == ESP8266_PENDING);
            f.limit = 1u;
            const esp8266_budget_t budget = {rx, 16u, 1u, 0u};
            esp8266_work_t work;
            for (size_t i = 0u; i < split; ++i) {
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                assert(work.tx_bytes == 1u && f.count == i + 1u);
            }
            memcpy(f.inbound, command, split);
            f.inbound_length = split;
            for (size_t i = 0u; i < 80u && f.count < sizeof(command) - 1u; ++i) {
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                assert(work.tx_bytes <= 1u);
            }
            assert(f.count == sizeof(command) - 1u);
            assert(f.inbound_offset == f.inbound_length);
            assert(!memcmp(f.captured, command, f.count));
            assert(f.h.transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);

            const char reply[] = "\r\nOK\r\n>";
            const size_t rest = sizeof(command) - 1u - split;
            memcpy(f.inbound, command + split, rest);
            memcpy(f.inbound + rest, reply, sizeof(reply) - 1u);
            f.inbound_offset = 0u;
            f.inbound_length = rest + sizeof(reply) - 1u;
            for (size_t i = 0u; i < 80u && f.count < sizeof(command) + 1u; ++i) {
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
            }
            assert(f.count == sizeof(command) + 1u);
            assert(!memcmp(f.captured + sizeof(command) - 1u, f.borrowed, 2u));
            const char terminal[] = "\r\nRecv 2 bytes\r\nSEND OK\r\n";
            memcpy(f.inbound, terminal, sizeof(terminal) - 1u);
            f.inbound_offset = 0u;
            f.inbound_length = sizeof(terminal) - 1u;
            for (size_t i = 0u; i < 80u &&
                    f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
                const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
                assert(status == ESP8266_PENDING || status == ESP8266_OK);
            }
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.transaction_id == id && result.status == ESP8266_OK);
            assert(result.outcome == ESP8266_OUTCOME_SUCCEEDED);
            assert(result.bytes_accepted == 2u && result.bytes_confirmed == 2u);
        }
    }
}

/* Feed one complete wire fragment only after the previous bytes are read. */
static void feed_command_rx(fixture_t *f, const void *data, size_t length)
{
    assert(f->inbound_offset == f->inbound_length);
    assert(length <= sizeof(f->inbound));
    memcpy(f->inbound, data, length);
    f->inbound_offset = 0u;
    f->inbound_length = length;
}

/* Model echo on every accepted byte, not just one split. URCs and IPD
 * are separate framed tokens, not inserted into the middle of an echo line. */
static void test_command_echo_continuous(void)
{
    static const char command[] = "AT+CIPSEND=1,7\r\n";
    for (size_t rx = 1u; rx <= 16u; rx *= 2u) {
        for (unsigned int echo = 0u; echo < 2u; ++echo) {
            for (unsigned int interleave = 0u; interleave < 2u; ++interleave) {
#if !ESP8266_ENABLE_RX_LINEAR_BUFFER && !ESP8266_ENABLE_RX_RING_BUFFER
                if (interleave) {
                    continue;
                }
#endif
                fixture_t f;
                setup_admission(&f, ESP8266_TX_BORROWED, true);
                f.limit = 1u;
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
                esp8266_profile_t active = profile;
                uint8_t storage[16];
                const uint8_t binary[] = {0u, 'O', 'K', '\r', '\n', '>', 255u};
                if (interleave) {
                    active.limits.max_frame_length = sizeof(storage);
                    f.h.profile = &active;
                    f.h.firmware_caps.known |= ESP8266_FW_ACTIVE_RX;
                    f.h.firmware_caps.supported |= ESP8266_FW_ACTIVE_RX;
                    f.h.network.rx_mode = ESP8266_RX_MODE_ACTIVE;
                    f.h.network.remote_info_known = true;
                    f.h.config.network.max_rx_chunk_size = 3u;
#if ESP8266_ENABLE_RX_LINEAR_BUFFER
                    f.h.config.features |= ESP8266_FEATURE_RX_LINEAR;
                    f.links[0].rx.mode = ESP8266_RX_STORAGE_LINEAR;
#else
                    f.h.config.features |= ESP8266_FEATURE_RX_RING;
                    f.links[0].rx.mode = ESP8266_RX_STORAGE_RING;
#endif
                    f.links[0].rx.buffer = (esp8266_buffer_t){storage, sizeof(storage)};
                }
#endif
                const esp8266_budget_t budget = {rx, 16u, 1u, 0u};
                esp8266_work_t work;
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                assert(f.count == 1u);
                if (interleave) {
                    const esp8266_budget_t rx_only = {rx, 0u, 1u, 0u};
                    /* Fully framed asynchronous messages before the first echo byte. */
                    static const uint8_t frame[] = "+IPD,1,7:\x00OK\r\n>\xff";
#if ESP8266_ENABLE_WIFI_AP
                    const char urc[] = "+STA_CONNECTED:\"01:02:03:04:05:06\"\r\n";
                    feed_command_rx(&f, urc, sizeof(urc) - 1u);
                    for (size_t n = 0u; n < 80u &&
                            (f.inbound_offset != f.inbound_length ||
                             f.h.parser.chunk_offset != f.h.parser.chunk_length ||
                             f.h.parser.line_length || f.h.parser.cr_pending); ++n) {
                        assert(esp8266_process(&f.h, &rx_only, &work) == ESP8266_PENDING);
                        assert(f.count == 1u);
                    }
#endif
                    feed_command_rx(&f, frame, sizeof(frame) - 1u);
                    for (size_t n = 0u; n < 80u &&
                            (f.inbound_offset != f.inbound_length ||
                             f.h.parser.chunk_offset != f.h.parser.chunk_length ||
                             f.h.parser.state != ESP8266_PARSER_TEXT); ++n) {
                        assert(esp8266_process(&f.h, &rx_only, &work) == ESP8266_PENDING);
                        assert(f.count == 1u);
                    }
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
                    assert(f.links[0].buffered_rx_bytes == sizeof(binary));
                    assert(!memcmp(storage, binary, sizeof(binary)));
#endif
                }
                /* Explicit temporary TX backpressure between every two bytes. */
                for (size_t i = 1u; i < sizeof(command); ++i) {
                    if (echo) {
                        feed_command_rx(&f, f.captured + i - 1u, 1u);
                    }
                    if (i == sizeof(command) - 1u) {
                        break;
                    }
                    f.tx_status = ESP8266_IO_BUSY;
                    for (size_t n = 0u; n < 4u; ++n) {
                        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                        assert(!work.tx_bytes && f.count == i);
                    }
                    f.tx_status = ESP8266_IO_OK;
                    for (size_t n = 0u; n < 8u && f.count == i; ++n) {
                        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                    }
                    assert(f.count == i + 1u);
                }
                assert(f.count == sizeof(command) - 1u);
                assert(!memcmp(f.captured, command, f.count));
                if (echo) {
                    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                    assert(f.h.transaction.echo_seen);
                }
                const char reply[] = "\r\nOK\r\n>";
                feed_command_rx(&f, reply, sizeof(reply) - 1u);
                for (size_t n = 0u; n < 80u && f.count < sizeof(command) - 1u + sizeof(payload); ++n) {
                    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                }
                assert(f.count == sizeof(command) - 1u + sizeof(payload));
                assert(!memcmp(f.captured + sizeof(command) - 1u, payload, sizeof(payload)));
                const char terminal[] = "\r\nRecv 7 bytes\r\nSEND OK\r\n";
                feed_command_rx(&f, terminal, sizeof(terminal) - 1u);
                for (size_t n = 0u; n < 80u &&
                        f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++n) {
                    const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
                    assert(status == ESP8266_PENDING || status == ESP8266_OK);
                }
                esp8266_transaction_result_t result;
                assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
                assert(result.status == ESP8266_OK && result.transaction_id == 1u &&
                    result.outcome == ESP8266_OUTCOME_SUCCEEDED && f.h.synchronized);
                assert(result.bytes_accepted == sizeof(payload) &&
                    result.bytes_confirmed == sizeof(payload));
            }
        }
    }
}

/* RX never goes idle: a complete benign URC on every owner pass.
 * An admitted but unexposed command must still wait. Once started, a
 * drained complete token can authorize one bounded command TX offer. */
static void test_command_rx_fairness(void)
{
    static const char urc[] = "WIFI CONNECTED\r\n";
    static const char command[] = "AT+CIPSEND=1,7\r\n";
    const esp8266_budget_t budget = {32u, 16u, 1u, 0u};
    fixture_t f;
    setup_admission(&f, ESP8266_TX_BORROWED, true);
    f.limit = 1u;
    esp8266_work_t work;
    feed_command_rx(&f, urc, sizeof(urc) - 1u);
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
    assert(!work.tx_bytes && !f.count);
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
    assert(work.tx_bytes == 1u && f.count == 1u);
    for (size_t i = 1u; i < sizeof(command) - 1u; ++i) {
        feed_command_rx(&f, urc, sizeof(urc) - 1u);
        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
        assert(work.rx_bytes == sizeof(urc) - 1u && work.tx_bytes == 1u);
        assert(f.count == i + 1u);
    }
    assert(f.h.transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);
    assert(!memcmp(f.captured, command, sizeof(command) - 1u));

    /* Do not skip a coalesced, as yet unclassified restart token. */
    setup_admission(&f, ESP8266_TX_BORROWED, true);
    f.limit = 1u;
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
    const char restart[] = "WIFI CONNECTED\r\nready\r\n";
    feed_command_rx(&f, restart, sizeof(restart) - 1u);
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
    assert(!work.tx_bytes && f.count == 1u);
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_ERROR_SYNC_LOST);
    assert(!work.tx_bytes && f.count == 1u && !f.h.synchronized);
}

/* A qualified prompt already owns the payload phase. Benign, drained
 * asynchronous text must not starve that phase, even before its first byte. */
static void test_payload_rx_fairness(void)
{
    static const char urc[] = "WIFI CONNECTED\r\n";
    const esp8266_budget_t budget = {32u, 16u, 1u, 0u};
    fixture_t f;
    setup_admission(&f, ESP8266_TX_BORROWED, true);
    prompt_chain(&f);
    f.limit = 1u;
    esp8266_work_t work;
    for (size_t i = 0u; i < sizeof(payload); ++i) {
        feed_command_rx(&f, urc, sizeof(urc) - 1u);
        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
        assert(work.rx_bytes == sizeof(urc) - 1u && work.tx_bytes == 1u);
        assert(f.count == 16u + i + 1u);
    }
    assert(f.h.transaction.state == ESP8266_TRANSACTION_WAIT_SEND_RESULT);
    assert(!memcmp(f.captured + 16u, payload, sizeof(payload)));

    /* A retained close must be dispatched before offering payload. */
    setup_admission(&f, ESP8266_TX_BORROWED, true);
    prompt_chain(&f);
    const char closed[] = "WIFI CONNECTED\r\n1,CLOSED\r\n";
    feed_command_rx(&f, closed, sizeof(closed) - 1u);
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
    assert(!work.tx_bytes && f.count == 16u);
    const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
    assert(status == ESP8266_PENDING || status == ESP8266_ERROR_CONNECTION_LOST);
    assert(!work.tx_bytes && f.count == 16u);
    if (f.h.terminal.state == ESP8266_MAILBOX_RESERVED) {
        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_ERROR_CONNECTION_LOST);
    }
    assert(!work.tx_bytes && f.count == 16u && !f.h.synchronized);
}

#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
/* Exercise final frame boundaries in both TX phases with a fragmented
 * binary token. No TX is permitted until all bytes are committed to RX. */
static void test_binary_rx_fairness(void)
{
    static const uint8_t frame[] = "+IPD,1,7:\x00OK\r\n>\xff";
    static const uint8_t binary[] = {0u, 'O', 'K', '\r', '\n', '>', 255u};
    for (unsigned int phase = 0u; phase < 2u; ++phase) {
        for (size_t rx = 1u; rx <= 32u; rx *= 2u) {
            fixture_t f;
            setup_admission(&f, ESP8266_TX_BORROWED, true);
            esp8266_profile_t active = profile;
            uint8_t storage[sizeof(binary)];
            active.limits.max_frame_length = sizeof(storage);
            f.h.profile = &active;
            f.h.firmware_caps.known |= ESP8266_FW_ACTIVE_RX;
            f.h.firmware_caps.supported |= ESP8266_FW_ACTIVE_RX;
            f.h.network.rx_mode = ESP8266_RX_MODE_ACTIVE;
            f.h.network.remote_info_known = true;
            f.h.config.network.max_rx_chunk_size = 3u;
#if ESP8266_ENABLE_RX_LINEAR_BUFFER
            f.h.config.features |= ESP8266_FEATURE_RX_LINEAR;
            f.links[0].rx.mode = ESP8266_RX_STORAGE_LINEAR;
#else
            f.h.config.features |= ESP8266_FEATURE_RX_RING;
            f.links[0].rx.mode = ESP8266_RX_STORAGE_RING;
#endif
            f.links[0].rx.buffer = (esp8266_buffer_t){storage, sizeof(storage)};
            const esp8266_budget_t budget = {rx, 1u, 1u, 0u};
            esp8266_work_t work;
            if (phase) {
                prompt_chain(&f);
            } else {
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
            }
            const size_t before = f.count;
            feed_command_rx(&f, frame, sizeof(frame) - 1u);
            for (size_t n = 0u; n < 80u; ++n) {
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                if (f.links[0].buffered_rx_bytes == sizeof(binary)) {
                    assert(work.tx_bytes == 1u && f.count == before + 1u);
                    break;
                }
                assert(!work.tx_bytes && f.count == before);
            }
            assert(f.links[0].buffered_rx_bytes == sizeof(binary));
            assert(!memcmp(storage, binary, sizeof(binary)));
            assert(f.count == before + 1u);
            assert(f.h.parser.state == ESP8266_PARSER_TEXT);
            assert(f.h.transaction.state == (phase ?
                ESP8266_TRANSACTION_PAYLOAD_TX : ESP8266_TRANSACTION_COMMAND_TX));
        }
    }
}
#endif

/* Neither unrelated text nor a prefix ahead of the accepted offset authorizes TX.
 * A valid prefix does not bypass a zero budget, cancellation, deadline or UART error. */
static void test_command_echo_containment(void)
{
    static const char *const prefixes[] = {"X", "AT", "A\r", "A", "A", "A", "A"};
    const esp8266_budget_t budget = {8u, 8u, 1u, 0u};
    for (size_t i = 0u; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        fixture_t f;
        setup_admission(&f, ESP8266_TX_BORROWED, true);
        f.limit = 1u;
        esp8266_work_t work;
        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING && f.count == 1u);
        feed_command_rx(&f, prefixes[i], strlen(prefixes[i]));
        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
        assert(!work.tx_bytes && f.count == 1u);
        if (i < 3u) {
            for (size_t n = 0u; n < 4u; ++n) {
                assert(esp8266_process(&f.h, &budget, &work) == ESP8266_PENDING);
                assert(!work.tx_bytes && f.count == 1u);
            }
        } else {
            const esp8266_budget_t no_tx = {8u, 0u, 1u, 0u};
            const esp8266_budget_t no_rx = {0u, 8u, 1u, 0u};
            assert(esp8266_process(&f.h, &no_tx, &work) == ESP8266_PENDING);
            assert(!work.tx_bytes && f.count == 1u);
            assert(esp8266_process(&f.h, &no_rx, &work) == ESP8266_PENDING);
            assert(!work.tx_bytes && f.count == 1u);
        }
        esp8266_status_t expected = ESP8266_ERROR_TIMEOUT;
        if (i == 4u) {
            assert(esp8266_cancel(&f.h, 1u) == ESP8266_PENDING);
            expected = ESP8266_ERROR_CANCELED;
        } else if (i == 5u) {
            f.tx_status = ESP8266_IO_ERROR;
            expected = ESP8266_ERROR_UART;
        } else if (i == 6u) {
            f.h.transaction.overall_deadline_ms = f.now;
        } else {
            f.now = f.h.transaction.phase_deadline_ms;
        }
        const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
        assert(status == (i == 5u ? ESP8266_ERROR_UART : ESP8266_OK));
        esp8266_transaction_result_t result;
        assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
        assert(result.status == expected && result.outcome == ESP8266_OUTCOME_UNKNOWN);
        assert(result.transaction_id == 1u && !result.bytes_accepted &&
            !result.bytes_confirmed && !f.h.synchronized);
        assert(f.count == (i == 5u ? 2u : 1u));
    }
}

/* SYSLOG evidence belongs to a fully transmitted command before its prompt.
 * No payload may be offered after a diagnostic or contradictory terminal. */
static void test_syslog_executor(void)
{
    static const char *const replies[] = {
        "\r\nERR CODE:0x01090000\r\nERROR\r\n",
        "\r\nERR CODE:0x01090000\r\nOK\r\n>",
        "\r\nERR CODE:0x01090000\r\nERR CODE:0x01090000\r\nERROR\r\n",
        "\r\nERR CODE:0x0109000g\r\nERROR\r\n",
        "\r\nERR CODE:0x01090000\r\n",
        "\r\n+LINK_CONN:0,1\r\nOK\r\n>"
    };
    for (size_t rx = 1u; rx <= 24u; ++rx) {
        for (size_t i = 0u; i < sizeof(replies) / sizeof(replies[0]); ++i) {
            fixture_t f;
            setup_admission(&f, ESP8266_TX_BORROWED, true);
            f.executor = true;
            f.command_reply = replies[i];
            const esp8266_budget_t budget = {rx, 4u, 1u, 0u};
            for (unsigned int n = 0u; n < 180u &&
                    f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++n) {
                esp8266_work_t work;
                const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
                assert(status == ESP8266_OK || status == ESP8266_PENDING ||
                    status == ESP8266_ERROR_PROTOCOL);
                if (i == 4u && f.h.transaction.firmware_error_code) {
                    assert(f.h.terminal.state == ESP8266_MAILBOX_RESERVED);
                    assert(f.h.transaction.phase_deadline_ms == NOW + UINT32_C(10));
                    f.now = f.h.transaction.phase_deadline_ms;
                }
            }
            esp8266_transaction_result_t result;
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.transaction_id == 1u && result.session_id == 5u);
            assert(result.status == (i == 0u ? ESP8266_ERROR_FIRMWARE :
                (i == 4u ? ESP8266_ERROR_TIMEOUT : ESP8266_ERROR_PROTOCOL)));
            assert(result.outcome == (i == 0u ? ESP8266_OUTCOME_FAILED : ESP8266_OUTCOME_UNKNOWN));
            assert(result.firmware_error_valid == (i == 0u));
            assert(result.firmware_error_code == (i == 0u ? UINT32_C(0x01090000) : 0u));
            assert(!result.bytes_accepted && !result.bytes_confirmed_valid && f.count == 16u);
        }
    }
}

/* Reusing the typed payload geometry must preserve admission guards and
 * rejection precedence. Raw commands still validate their own payload. */
static void test_send_prepare_guards(void)
{
    for (unsigned int raw = 0u; raw <= (ESP8266_ENABLE_CUSTOM_AT ? 1u : 0u); ++raw) {
        for (unsigned int i = 0u; i < (raw ? 7u : 6u); ++i) {
            fixture_t f;
            setup_admission(&f, ESP8266_TX_BORROWED, !raw);
            assert(esp8266_cancel(&f.h, 1u) == ESP8266_PENDING);
            esp8266_transaction_result_t result;
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            esp8266_profile_t limited = profile;
            esp8266_send_request_t request = {
                .connection = &f.links[0].handle,
                .payload = {f.borrowed, sizeof(payload)},
                .tx_mode = ESP8266_TX_BORROWED
            };
            esp8266_status_t expected = ESP8266_ERROR_INVALID_ARG;
            const char *wire = "AT+CIPSEND=1,7";
            switch (i) {
            case 0u:
                request.payload = (esp8266_const_buffer_t){0};
                break;
            case 1u:
                limited.limits.max_send_length = 6u;
                f.h.profile = &limited;
                expected = ESP8266_ERROR_BUFFER_OVERFLOW;
                break;
            case 2u:
                request.payload.data = f.rx;
                break;
            case 3u:
                f.h.config.workspace.command.capacity = 8u;
                expected = ESP8266_ERROR_BUFFER_OVERFLOW;
                break;
            case 4u:
                f.h.config.workspace.command.capacity = 8u;
                request.payload = (esp8266_const_buffer_t){0};
                expected = raw ? ESP8266_ERROR_BUFFER_OVERFLOW : ESP8266_ERROR_INVALID_ARG;
                break;
            case 5u:
                request.options.tx_timeout_ms = UINT32_MAX;
                break;
            default:
                wire = "AT+CIPSEND=1,6";
                expected = ESP8266_ERROR_UNSUPPORTED;
                break;
            }
            unsigned char before[sizeof(f)];
            memcpy(before, &f, sizeof(f));
            esp8266_transaction_id_t id = 99u;
            esp8266_status_t status;
#if ESP8266_ENABLE_CUSTOM_AT
            if (raw) {
                const esp8266_command_t command = {
                    .command = {(const uint8_t *)wire, strlen(wire)},
                    .payload = request.payload, .options = request.options,
                    .effects = ESP8266_AT_EFFECT_NETWORK,
                    .completion = ESP8266_COMPLETION_PROMPT_SEND,
                    .tx_mode = request.tx_mode
                };
                status = esp8266_submit(&f.h, &command, &id);
            } else
#endif
            {
                (void)wire;
                status = esp8266_send(&f.h, &request, &id);
            }
            assert(status == expected && id == 99u);
            assert(!memcmp(before, &f, sizeof(f)));
            assert(!f.calls && !f.providers);
        }
    }
}

static void test_rejections(void)
{
    for (unsigned int i = 0u; i < 10u; ++i) {
        fixture_t f;
        setup(&f, ESP8266_TX_BORROWED);
        esp8266_status_t expected = ESP8266_ERROR_CONNECTION_LOST;
        switch (i) {
        case 0u: ++f.links[0].handle.generation; break;
        case 1u: ++f.links[0].handle.session_id; break;
        case 2u: f.links[0].state = ESP8266_CONNECTION_CLOSED; break;
        case 3u: f.links[0].rx_data_lost = true; break;
        case 4u: f.h.network.table_valid = false; break;
        case 5u: f.links[1] = f.links[0]; break;
        case 6u: f.h.firmware_caps.known = 0u; break;
        case 7u: f.h.transaction.cancel_requested = true; expected = ESP8266_ERROR_CANCELED; break;
        case 8u: f.h.transaction.phase_deadline_ms = NOW; expected = ESP8266_ERROR_TIMEOUT; break;
        default: f.h.config.network.max_tx_chunk_size = 0u;
            expected = ESP8266_ERROR_INVALID_STATE; break;
        }
        assert(esp8266_transaction_command_step(&f.h, NOW, 8u).status == expected);
        assert(!f.calls);
    }
    fixture_t f;
    setup(&f, ESP8266_TX_BORROWED);
    prompt_chain(&f);
    const size_t before = f.calls;
    ++f.links[0].handle.generation;
    assert(esp8266_transaction_payload_step(&f.h, NOW, 3u).status == ESP8266_ERROR_CONNECTION_LOST);
    assert(f.calls == before);
    --f.links[0].handle.generation;
    f.tx_status = ESP8266_IO_BUSY;
    assert(esp8266_transaction_payload_step(&f.h, NOW, 3u).status == ESP8266_ERROR_BUSY);
    assert(!f.h.transaction.payload_offset);
    f.tx_status = ESP8266_IO_ERROR;
    assert(esp8266_transaction_payload_step(&f.h, NOW, 3u).status == ESP8266_ERROR_UART);
    assert(f.h.transaction.payload_offset == 3u && f.h.transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX);
    assert(f.h.tx_quiescence_required);
}

/* Admission and execution use the same unique live-record resolution. */
static void test_target_resolution(void)
{
    fixture_t f;
    setup(&f, ESP8266_TX_BORROWED);
    esp8266_handle_t *h = &f.h;
    assert(esp8266_transaction_send_target(h, 1u) == &f.links[0]);
    assert(!esp8266_transaction_send_target(h, 0u));
    assert(!esp8266_transaction_send_target(h, UINT32_MAX));
    f.links[1] = f.links[0];
    assert(!esp8266_transaction_send_target(h, 1u));
    f.links[1].state = ESP8266_CONNECTION_CLOSED;
    assert(esp8266_transaction_send_target(h, 1u) == &f.links[0]);
    f.links[0].handle.generation = 0u;
    assert(!esp8266_transaction_send_target(h, 1u));
    f.links[0].handle.generation = 42u;
    f.links[0].role = ESP8266_ROLE_DATAGRAM;
    assert(!esp8266_transaction_send_target(h, 1u));
    f.links[0].role = ESP8266_ROLE_CLIENT;
    h->firmware_caps.supported &= ~(ESP8266_FW_TCP_CLIENT | ESP8266_FW_TLS_CLIENT);
    assert(!esp8266_transaction_send_target(h, 1u));
    assert(!f.calls && !f.providers);
}

static void test_payload_guards(void)
{
    fixture_t f;
    setup(&f, ESP8266_TX_BORROWED);
    prompt_chain(&f);
    const size_t calls = f.calls;
    esp8266_handle_t *h = &f.h;
    assert(esp8266_transaction_payload_step(h, NOW, 0u).status == ESP8266_ERROR_NO_DATA);
    ++h->parser.chunk_length;
    assert(esp8266_transaction_payload_step(h, NOW, 3u).status == ESP8266_ERROR_BUSY);
    --h->parser.chunk_length;
    h->transaction.cancel_requested = true;
    assert(esp8266_transaction_payload_step(h, NOW, 3u).status == ESP8266_ERROR_CANCELED);
    h->transaction.cancel_requested = false;
    assert(esp8266_transaction_payload_step(h, NOW + UINT32_C(9), 3u).status ==
        ESP8266_ERROR_TIMEOUT);
    const esp8266_response_result_t closed = {.kind = ESP8266_RESPONSE_CLOSED,
        .link_id = 1u, .link_id_valid = true};
    assert(esp8266_transaction_send_response(h, &closed, NOW).status ==
        ESP8266_ERROR_CONNECTION_LOST);
    assert(response(&f, ESP8266_RESPONSE_ERROR).outcome == ESP8266_OUTCOME_UNKNOWN);
    assert(f.calls == calls && !h->transaction.payload_offset);
}

#if ESP8266_ENABLE_TX_STREAM
static void test_provider_errors(void)
{
    for (unsigned int i = 1u; i <= 9u; ++i) {
        fixture_t f;
        setup(&f, ESP8266_TX_STREAM);
        prompt_chain(&f);
        const size_t calls = f.calls;
        f.provider_mode = i;
        assert(esp8266_transaction_payload_step(&f.h, NOW, 0u).status == ESP8266_ERROR_NO_DATA);
        assert(!f.providers);
        assert(esp8266_transaction_payload_step(&f.h, NOW, 3u).status ==
            (i == 1u ? ESP8266_ERROR_BUSY : ESP8266_ERROR_PORT));
        assert(f.providers == 1u && f.calls == calls && !f.h.transaction.payload_offset);
    }
    fixture_t f;
    setup(&f, ESP8266_TX_STREAM);
    prompt_chain(&f);
    assert(esp8266_transaction_payload_step(&f.h, NOW, 3u).status == ESP8266_PENDING);
    f.tx_status = ESP8266_IO_BUSY;
    assert(esp8266_transaction_payload_step(&f.h, NOW, 2u).status == ESP8266_ERROR_BUSY);
    assert(f.providers == 1u && f.h.transaction.tx_chunk_offset == 0u);
    f.tx_status = ESP8266_IO_OK;
    assert(esp8266_transaction_payload_step(&f.h, NOW, 2u).accepted == 2u);
    assert(f.providers == 1u && f.h.transaction.tx_chunk_offset == 2u);
    assert(esp8266_transaction_payload_step(&f.h, NOW, 2u).accepted == 1u);
    assert(f.providers == 1u);
    assert(esp8266_transaction_payload_step(&f.h, NOW, 2u).status == ESP8266_PENDING);
    assert(f.providers == 2u);
}
#endif
#endif

int main(void)
{
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
    test_modes(ESP8266_TX_BORROWED);
    test_executor(ESP8266_TX_BORROWED);
    test_partial_command_echo();
    test_command_echo_continuous();
    test_command_rx_fairness();
    test_payload_rx_fairness();
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
    test_binary_rx_fairness();
#endif
    test_command_echo_containment();
    test_recv_contract();
    test_recv_executor_faults();
    test_recv_unowned();
    test_send_admission_boundary();
    test_syslog_executor();
    test_send_prepare_guards();
    test_rejections();
    test_target_resolution();
    test_payload_guards();
#if ESP8266_ENABLE_TX_COPY
    test_modes(ESP8266_TX_COPY);
    test_executor(ESP8266_TX_COPY);
#endif
#if ESP8266_ENABLE_TX_STREAM
    test_modes(ESP8266_TX_STREAM);
    test_executor(ESP8266_TX_STREAM);
    test_provider_errors();
#endif
    puts("T04 PASS: actual submit, prompt chain, send modes, target and provider failures");
#else
    puts("T04 excluded: public admission or TCP/TLS disabled");
#endif
    return 0;
}
