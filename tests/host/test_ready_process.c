/** @file test_ready_process.c
 * @brief T08C6B READY executor with public submit and synthetic qualified session.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_CUSTOM_AT
static const char *const stems[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"
};
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = {.supported = true, .required_capabilities = ESP8266_FW_BASE_AT},
    [ESP8266_CMD_GMR][ESP8266_AT_EXECUTE] = {.supported = true, .required_capabilities = ESP8266_FW_VERSION_QUERY}
};
static const esp8266_profile_t profile = {
    .commands = {stems, ESP8266_CMD_COUNT}, .rules = rules, .rule_count = ESP8266_CMD_COUNT,
    .limits = {.max_command_length = 256u},
    .family = ESP8266_FIRMWARE_ESP_AT, .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};
typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    uint8_t line[64], wire[64], chunk[32], response[64];
    uint8_t incoming[128], captured[8];
    size_t read_offset, read_length, written;
    esp8266_time_t now;
    uint32_t faults, tx_delay;
    unsigned int reads, writes, idle_calls;
    bool echo, error, respond;
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[4];
#endif
} fixture_t;

static void enqueue(fixture_t *f, const char *s)
{
    const size_t n = strlen(s);
    assert(n <= sizeof(f->incoming) - f->read_length);
    memcpy(f->incoming + f->read_length, s, n);
    f->read_length += n;
}

static uint32_t clock_now(void *context)
{
    return ((fixture_t *)context)->now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    ++f->reads;
    const size_t available = f->read_length - f->read_offset;
    const size_t n = capacity < available ? capacity : available;
    if (n) {
        memcpy(data, f->incoming + f->read_offset, n);
        f->read_offset += n;
    }
    return (esp8266_rx_result_t){n, f->faults, ESP8266_IO_OK};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *data, size_t length)
{
    fixture_t *f = context;
    ++f->writes;
    assert(length <= sizeof(f->captured) - f->written);
    memcpy(f->captured + f->written, data, length);
    f->written += length;
    f->now += f->tx_delay;
    if (f->written == sizeof(f->captured) && f->respond) {
        if (f->echo) {
            enqueue(f, "AT+GMR\r\n");
        }
        enqueue(f, "WIFI CONNECTED\r\n");
        enqueue(f, "version:example\r\n");
        enqueue(f, f->error ? "ERROR\r\n" : "OK\r\n");
    }
    return (esp8266_tx_result_t){length, ESP8266_IO_OK};
}

static esp8266_io_status_t idle(void *context)
{
    ++((fixture_t *)context)->idle_calls;
    return ESP8266_IO_OK;
}

static void setup(fixture_t *f, esp8266_time_t now)
{
    *f = (fixture_t){0};
    f->now = now;
    f->respond = true;
    f->port.context = f;
    f->port.required = (esp8266_required_ops_t){read_rx, write_tx, clock_now};
    f->port.capabilities = ESP8266_HW_TX_QUIESCENCE;
    f->port.optional.query_tx_idle = idle;
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    h->next_transaction_id = 1u;
    h->profile = &profile;
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_VERSION_QUERY | ESP8266_FW_NORMAL_MODE;
    h->firmware_caps = (esp8266_firmware_caps_t){caps, caps};
    h->config.features = ESP8266_FEATURE_CUSTOM_AT;
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.command = (esp8266_buffer_t){f->wire, sizeof(f->wire)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->config.timeouts = (esp8266_timeout_config_t){
        .tx_ms = 100u, .command_ms = 100u, .overall_ms = 500u, .frame_ms = 50u
    };
#if ESP8266_ENABLE_EVENT_QUEUE
    h->config.features |= ESP8266_FEATURE_EVENT_QUEUE;
    h->config.event_storage = (esp8266_event_storage_t){f->events, 4u};
#endif
}

static esp8266_transaction_id_t submit(fixture_t *f, size_t capacity)
{
    const esp8266_command_t command = {
        .command = {(const uint8_t *)"AT+GMR", 6u},
        .response = {capacity ? f->response : NULL, capacity}
    };
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(&f->h, &command, &id) == ESP8266_PENDING);
    return id;
}

static esp8266_status_t step(fixture_t *f, size_t rx, size_t tx, size_t events)
{
    const esp8266_budget_t budget = {rx, tx, 1u, events};
    esp8266_work_t work = {0};
    const size_t written = f->written, read = f->read_offset;
    const unsigned int reads = f->reads, writes = f->writes;
    const esp8266_status_t status = esp8266_process(&f->h, &budget, &work);
    assert(work.rx_bytes == f->read_offset - read && work.rx_bytes <= rx);
    assert(work.tx_bytes == f->written - written && work.tx_bytes <= tx);
    assert(work.events <= events && work.transitions == 1u);
    assert(f->reads - reads <= 1u && f->writes - writes <= 1u);
    return status;
}

static void test_sequences(void)
{
    unsigned int cases = 0u;
    for (size_t tx = 1u; tx <= 8u; ++tx) {
        for (size_t rx = 1u; rx <= 4u; ++rx) {
            for (unsigned int error = 0u; error < 2u; ++error) {
                for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
                    fixture_t f;
                    setup(&f, wrap ? UINT32_MAX - 2u : 7u);
                    f.error = error != 0u;
                    /* Backend emits echo only after all command bytes are accepted. */
                    f.echo = true;
                    const esp8266_transaction_id_t id = submit(&f, sizeof(f.response));
                    assert(step(&f, 0u, tx, 0u) == ESP8266_PENDING && !f.written);
                    for (unsigned int i = 0u; i < 100u && f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
                        const esp8266_status_t status = step(&f, rx, tx, 0u);
                        assert(status == ESP8266_PENDING || status == ESP8266_OK);
                    }
                    assert(f.h.terminal.state == ESP8266_MAILBOX_PENDING && f.h.synchronized);
                    assert(f.written == 8u && !memcmp(f.captured, "AT+GMR\r\n", 8u));
                    assert(f.h.tx_quiescence_required);
                    esp8266_transaction_result_t result;
                    assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
                    assert(result.transaction_id == id && result.session_id == 7u);
                    assert(result.status == (error ? ESP8266_ERROR_FIRMWARE : ESP8266_OK));
                    assert(result.outcome == (error ? ESP8266_OUTCOME_FAILED : ESP8266_OUTCOME_SUCCEEDED));
                    assert(result.response_length == sizeof("version:example\r\n") - 1u);
                    assert(!memcmp(f.response, "version:example\r\n", result.response_length));
                    assert(esp8266_has_pending(&f.h));
                    assert(step(&f, rx, tx, 0u) == ESP8266_OK && f.idle_calls == 1u);
                    assert(!esp8266_has_pending(&f.h));
                    assert(!f.h.tx_quiescence_required && submit(&f, 0u) == id + 1u);
#if ESP8266_ENABLE_EVENT_QUEUE
                    assert(f.h.event_loss && f.h.dropped_events != 0u);
#endif
                    ++cases;
                }
            }
        }
    }
    printf("PASS: %u READY command sequences\n", cases);
}

/* SYSLOG detail is evidence for one ERROR, not an ordinary response line.
 * Exercise the standard command executor without relying on send primitives. */
static void test_syslog_standard(void)
{
    static const char *const replies[] = {
        "ERR CODE:0x01090000\r\nERROR\r\n",
        "ERR CODE:0x01090000\r\nOK\r\n",
        "ERR CODE:0x01090000\r\nERR CODE:0x01090000\r\nERROR\r\n",
        "ERR CODE:0x01090000\r\n",
        "ERROR\r\n"
    };
    for (size_t rx = 1u; rx <= 24u; ++rx) {
        for (size_t i = 0u; i < sizeof(replies) / sizeof(replies[0]); ++i) {
            fixture_t f;
            setup(&f, UINT32_MAX - 2u);
            f.respond = false;
            const esp8266_transaction_id_t id = submit(&f, sizeof(f.response));
            assert(step(&f, rx, 8u, 0u) == ESP8266_PENDING);
            assert(f.written == 8u && f.h.transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);
            const esp8266_time_t deadline = f.h.transaction.phase_deadline_ms;
            enqueue(&f, replies[i]);
            for (unsigned int n = 0u; n < 128u &&
                    f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++n) {
                const esp8266_status_t status = step(&f, rx, 8u, 0u);
                assert(status == ESP8266_PENDING || status == ESP8266_OK ||
                    status == ESP8266_ERROR_PROTOCOL);
                if (f.h.terminal.state == ESP8266_MAILBOX_RESERVED &&
                    f.h.transaction.firmware_error_code) {
                    assert(f.h.transaction.phase_deadline_ms == deadline);
                    if (i == 3u) {
                        f.now = deadline;
                    }
                }
            }
            esp8266_transaction_result_t result;
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.transaction_id == id && result.session_id == 7u);
            const bool failed = i == 0u || i == 4u;
            assert(result.status == (failed ? ESP8266_ERROR_FIRMWARE :
                (i == 3u ? ESP8266_ERROR_TIMEOUT : ESP8266_ERROR_PROTOCOL)));
            assert(result.outcome == (failed ? ESP8266_OUTCOME_FAILED : ESP8266_OUTCOME_UNKNOWN));
            assert(result.firmware_error_valid == (i == 0u));
            assert(result.firmware_error_code == (i == 0u ? UINT32_C(0x01090000) : 0u));
            assert(!result.response_length && f.written == 8u);
            assert(!f.h.transaction.firmware_error_code);
            assert(f.h.synchronized == failed);
            if (failed) {
                assert(step(&f, rx, 8u, 0u) == ESP8266_OK);
                assert(submit(&f, 0u) == id + 1u);
                assert(!f.h.transaction.firmware_error_code);
            }
        }
    }
}

static void test_failures(void)
{
    fixture_t f;
    setup(&f, 0u);
    (void)submit(&f, 0u);
    f.faults = ESP8266_RX_OVERRUN;
    assert(step(&f, 0u, 8u, 0u) == ESP8266_ERROR_DATA_LOSS);
    assert(f.h.state == ESP8266_STATE_FAULT && !f.written);
    assert(f.h.terminal.result.outcome == ESP8266_OUTCOME_UNKNOWN);
    assert(f.h.fault.valid && f.h.fault.latched);
    assert(f.h.fault.source == ESP8266_ERROR_SOURCE_UART &&
           f.h.fault.status == ESP8266_ERROR_DATA_LOSS &&
           f.h.fault.uart_faults == ESP8266_RX_OVERRUN);
    assert(f.h.fault.session_id == 7u && f.h.fault.transaction_id == 1u);
    setup(&f, 0u);
    (void)submit(&f, 0u);
    f.now = f.h.transaction.phase_deadline_ms;
    assert(step(&f, 0u, 8u, 0u) == ESP8266_OK);
    assert(f.h.terminal.result.outcome == ESP8266_OUTCOME_NOT_EXECUTED);
    assert(f.h.terminal.result.status == ESP8266_ERROR_TIMEOUT && !f.written);
    setup(&f, 0u);
    (void)submit(&f, 0u);
    f.tx_delay = 100u;
    assert(step(&f, 8u, 8u, 0u) == ESP8266_OK);
    assert(f.h.terminal.result.status == ESP8266_ERROR_TIMEOUT &&
           f.h.terminal.result.outcome == ESP8266_OUTCOME_UNKNOWN);
    assert(f.h.state == ESP8266_STATE_UNSYNCHRONIZED && f.written == 8u);

    setup(&f, 0u);
    const esp8266_transaction_id_t id = submit(&f, 0u);
    assert(step(&f, 8u, 1u, 0u) == ESP8266_PENDING);
    assert(esp8266_cancel(&f.h, id) == ESP8266_PENDING);
    assert(step(&f, 0u, 8u, 0u) == ESP8266_OK);
    assert(f.h.terminal.result.status == ESP8266_ERROR_CANCELED && f.written == 1u);

    setup(&f, 0u);
    (void)submit(&f, 1u);
    for (unsigned int i = 0u; i < 20u && f.h.state == ESP8266_STATE_READY; ++i) {
        const esp8266_status_t status = step(&f, 32u, 8u, 1u);
        assert(status == ESP8266_PENDING || status == ESP8266_ERROR_BUFFER_OVERFLOW);
    }
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.terminal.result.response_length == 0u);
    assert(f.h.terminal.result.status == ESP8266_ERROR_BUFFER_OVERFLOW);
    assert(f.h.fault.source == ESP8266_ERROR_SOURCE_TRANSACTION &&
           f.h.fault.status == ESP8266_ERROR_BUFFER_OVERFLOW && !f.h.fault.uart_faults);

    setup(&f, 0u);
    enqueue(&f, "+IPD,1:X");
    assert(step(&f, 32u, 8u, 0u) == ESP8266_ERROR_PROTOCOL);
    assert(f.h.state == ESP8266_STATE_FAULT && !f.written);

    setup(&f, 0u);
    (void)submit(&f, 0u);
    enqueue(&f, "OK\r\n");
    assert(step(&f, 32u, 8u, 0u) == ESP8266_ERROR_PROTOCOL);
    assert(!f.written && f.h.terminal.result.outcome == ESP8266_OUTCOME_UNKNOWN);
    assert(f.h.fault.source == ESP8266_ERROR_SOURCE_TRANSACTION &&
           f.h.fault.status == ESP8266_ERROR_PROTOCOL && !f.h.fault.uart_faults);
}

/* No header byte may be interpreted after the exact data prefix, regardless
 * of chunk partition, transaction ownership or optional event budget. */
static void test_header_partitions(void)
{
    const char *const frames[] = {"+IPD,1:X", "+CIPRECVDATA:1,X"};
    const size_t prefixes[] = {4u, sizeof("+CIPRECVDATA") - 1u};
    for (size_t type = 0u; type < 2u; ++type) {
        for (size_t rx = 1u; rx <= 16u; ++rx) {
            for (unsigned int active = 0u; active < 2u; ++active) {
                fixture_t f;
                setup(&f, 0u);
                if (active) {
                    (void)submit(&f, 0u);
                }
                enqueue(&f, frames[type]);
                esp8266_status_t status = ESP8266_PENDING;
                for (size_t i = 0u; i < 32u && status == ESP8266_PENDING; ++i) {
                    status = step(&f, rx, 8u, 0u);
                }
                assert(status == ESP8266_ERROR_PROTOCOL);
                assert(f.h.state == ESP8266_STATE_FAULT && !f.written);
                assert(f.h.fault.source == ESP8266_ERROR_SOURCE_PARSER);
                assert(f.h.parser.state == ESP8266_PARSER_LOST);
                assert(!f.h.parser.frame_deadline_valid);
                assert(f.h.parser.line_length == prefixes[type]);
                if (active) {
                    assert(f.h.terminal.state == ESP8266_MAILBOX_PENDING);
                    assert(f.h.terminal.result.outcome == ESP8266_OUTCOME_UNKNOWN);
                } else {
                    assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
                }
            }
        }
    }
}

static void test_pending_result(void)
{
    fixture_t f;
    setup(&f, 0u);
    (void)submit(&f, 0u);
    for (unsigned int i = 0u; i < 20u && f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
        const esp8266_status_t status = step(&f, 32u, 8u, 1u);
        assert(status == ESP8266_PENDING || status == ESP8266_OK);
    }
    assert(f.h.terminal.state == ESP8266_MAILBOX_PENDING);
    const esp8266_transaction_result_t prior = f.h.terminal.result;
    enqueue(&f, "ready\r\n");
    assert(step(&f, 32u, 8u, 1u) == ESP8266_ERROR_SYNC_LOST);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.terminal.state == ESP8266_MAILBOX_PENDING);
    assert(f.h.terminal.result.status == prior.status &&
           f.h.terminal.result.transaction_id == prior.transaction_id &&
           f.h.terminal.result.outcome == prior.outcome);
}
#endif

int main(void)
{
#if ESP8266_ENABLE_CUSTOM_AT
    test_sequences();
    test_syslog_standard();
    test_failures();
    test_pending_result();
    test_header_partitions();
#endif
    puts("PASS T08C6B: READY text executor, stop and containment");
    return 0;
}
