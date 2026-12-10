/** @file test_at_probe.c
 * @brief T08C2 bounded AT bootstrap, no public transaction or session commit.
 */
#include "esp8266_recovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    uint8_t line[32];
    uint8_t chunk[64];
    uint8_t rx[64];
    uint8_t wire[4];
    size_t read_offset;
    size_t read_length;
    size_t written;
    esp8266_time_t now;
    uint32_t rx_delay;
    uint32_t tx_delay;
    uint32_t faults;
    unsigned int rx_calls;
    unsigned int tx_calls;
    unsigned int clock_calls;
    esp8266_io_status_t rx_status;
    esp8266_io_status_t tx_status;
    bool echo;
    bool respond;
    bool tail;
    bool invalid_tx;
} fixture_t;

static const char *const stems[] = {
    [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"
};
static const uint8_t command[] = {'A', 'T', '\r', '\n'};

static void enqueue(fixture_t *f, const uint8_t *bytes, size_t count)
{
    assert(count <= sizeof(f->rx) - f->read_length);
    memcpy(f->rx + f->read_length, bytes, count);
    f->read_length += count;
}

static void enqueue_text(fixture_t *f, const char *text)
{
    enqueue(f, (const uint8_t *)text, strlen(text));
}

static uint32_t clock_now(void *context)
{
    fixture_t *f = context;
    ++f->clock_calls;
    return f->now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    ++f->rx_calls;
    f->now += f->rx_delay;
    if (f->rx_status == ESP8266_IO_BUSY) {
        return (esp8266_rx_result_t){.status = ESP8266_IO_BUSY};
    }
    const size_t available = f->read_length - f->read_offset;
    const size_t count = capacity < available ? capacity : available;
    if (count) {
        memcpy(data, f->rx + f->read_offset, count);
        f->read_offset += count;
    }
    return (esp8266_rx_result_t){count, f->faults, f->rx_status};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *data, size_t length)
{
    fixture_t *f = context;
    ++f->tx_calls;
    f->now += f->tx_delay;
    if (f->invalid_tx) {
        return (esp8266_tx_result_t){length + 1u, ESP8266_IO_OK};
    }
    if (f->tx_status == ESP8266_IO_BUSY) {
        return (esp8266_tx_result_t){0u, ESP8266_IO_BUSY};
    }
    assert(length <= sizeof(f->wire) - f->written);
    assert(memcmp(data, command + f->written, length) == 0);
    memcpy(f->wire + f->written, data, length);
    f->written += length;
    if (f->echo) {
        enqueue(f, data, length);
    }
    if (f->written == sizeof(command) && f->respond) {
        enqueue_text(f, "\r\nOK\r\n");
        if (f->tail) {
            enqueue_text(f, "Z");
        }
    }
    return (esp8266_tx_result_t){length, f->tx_status};
}

/* Three synthetic admissions: clean attach, controlled attach, manual recovery. */
static void setup(fixture_t *f, unsigned int owner, esp8266_time_t now)
{
    *f = (fixture_t){0};
    f->now = now;
    f->respond = true;
    f->port.context = f;
    f->port.required = (esp8266_required_ops_t){read_rx, write_tx, clock_now};
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->state = owner == 0u ? ESP8266_STATE_PROBING : ESP8266_STATE_RECOVERING;
    h->start_phase = owner == 2u ? ESP8266_START_FINISHED : ESP8266_START_QUEUED;
    h->start_deadline_ms = now + 100u;
    h->recovery.deadline_ms = now + 100u;
    h->recovery.deadline_valid = owner == 2u;
    h->config.attach_mode = owner == 0u ? ESP8266_ATTACH_CLEAN_SESSION :
        ESP8266_ATTACH_CONTROLLED_RESET;
    if (owner != 0u) {
        h->recovery.physical_phase = ESP8266_PHYSICAL_DONE;
        h->recovery.boot_phase = ESP8266_BOOT_QUALIFIED;
    }
    if (owner == 2u) {
        h->session_id = 9u;
        h->fault = (esp8266_fault_info_t){.latched = true, .valid = true,
            .status = ESP8266_ERROR_DATA_LOSS, .session_id = 9u};
    }
    h->next_transaction_id = 23u;
    h->config.command_table = (esp8266_command_table_t){stems, sizeof(stems) / sizeof(stems[0])};
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->config.timeouts.tx_ms = 20u;
    h->config.timeouts.command_ms = 30u;
    h->config.timeouts.overall_ms = 200u;
}

static esp8266_at_probe_result_t step(fixture_t *f, size_t rx, size_t tx)
{
    const unsigned int reads = f->rx_calls;
    const unsigned int writes = f->tx_calls;
    const unsigned int clocks = f->clock_calls;
    const esp8266_session_id_t session = f->h.session_id;
    const bool latched = f->h.fault.latched;
    const esp8266_at_probe_result_t r = esp8266_bootstrap_at_step(&f->h, rx, tx);
    assert(f->rx_calls - reads <= 1u && f->tx_calls - writes <= 1u);
    assert(f->clock_calls - clocks <= 3u);
    assert(r.rx_copied <= rx && r.rx_consumed <= rx && r.tx_accepted <= tx);
    assert(!f->h.synchronized && f->h.session_id == session);
    assert(f->h.fault.latched == latched && f->h.next_transaction_id == 23u);
    assert(f->h.terminal.state == ESP8266_MAILBOX_EMPTY &&
           f->h.transaction.state == ESP8266_TRANSACTION_IDLE);
    return r;
}

static void test_sequences(void)
{
    unsigned int cases = 0u;
    for (unsigned int owner = 0u; owner < 3u; ++owner) {
        for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
            for (size_t tx = 1u; tx <= 4u; ++tx) {
                for (size_t rx = 1u; rx <= 4u; ++rx) {
                    for (unsigned int echo = 0u; echo < 2u; ++echo) {
                        fixture_t f;
                        const esp8266_time_t now = wrap ? UINT32_MAX - 3u : 7u;
                        setup(&f, owner, now);
                        f.echo = echo != 0u;
                        assert(step(&f, rx, tx).status == ESP8266_PENDING);
                        assert(f.rx_calls == 0u && f.tx_calls == 0u);
                        assert(f.h.recovery.physical_deadline_ms == now + 20u);
                        assert(f.h.start_deadline_ms == now + (owner == 1u ? 200u : 100u));
                        assert(step(&f, 0u, tx).status == ESP8266_PENDING && f.tx_calls == 0u);
                        assert(step(&f, rx, 0u).status == ESP8266_PENDING && f.tx_calls == 0u);
                        esp8266_at_probe_result_t result = {0};
                        for (unsigned int i = 0u; i < 80u; ++i) {
                            result = step(&f, rx, tx);
                            assert(result.status == ESP8266_OK || result.status == ESP8266_PENDING);
                            if (result.status == ESP8266_OK) {
                                break;
                            }
                        }
                        assert(result.status == ESP8266_OK);
                        assert(f.written == sizeof(command) && memcmp(f.wire, command, sizeof(command)) == 0);
                        assert(f.h.recovery.at_probe_phase == ESP8266_AT_PROBE_DONE);
                        assert(f.h.recovery.at_probe_echo_seen == f.echo);
                        assert(f.h.tx_quiescence_required);
                        assert(f.h.recovery.deadline_ms == now + 100u);
                        assert(step(&f, rx, tx).status == ESP8266_ERROR_INVALID_STATE);
                        ++cases;
                    }
                }
            }
        }
    }
    printf("PASS: %u bounded AT probe sequences\n", cases);
}

static void arm(fixture_t *f)
{
    assert(step(f, 64u, 4u).status == ESP8266_PENDING);
}

static void send_all(fixture_t *f)
{
    arm(f);
    assert(step(f, 64u, 4u).status == ESP8266_PENDING);
    assert(f->h.recovery.at_probe_phase == ESP8266_AT_PROBE_WAIT);
}

static void test_protocol(void)
{
    fixture_t f;
    setup(&f, 0u, 0u);
    arm(&f);
    enqueue_text(&f, "OK\r\n");
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_PROTOCOL && f.tx_calls == 0u);

    setup(&f, 0u, 0u);
    arm(&f);
    assert(step(&f, 64u, 1u).tx_accepted == 1u);
    enqueue_text(&f, "OK\r\n");
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_PROTOCOL && f.written == 1u);

    const char *const unexpected[] = {
        "ERROR\r\n", "busy p...\r\n", "ready\r\n", "OKAY\r\n",
        "AT\r\nAT\r\nOK\r\n", "+IPD,4:OK\r\n", "WIFI CONNECTED\r\n"
    };
    for (size_t i = 0u; i < sizeof(unexpected) / sizeof(unexpected[0]); ++i) {
        setup(&f, 0u, 0u);
        f.respond = false;
        send_all(&f);
        enqueue_text(&f, unexpected[i]);
        assert(step(&f, 64u, 4u).status == ESP8266_ERROR_PROTOCOL);
        assert(f.h.recovery.at_probe_phase == ESP8266_AT_PROBE_FAILED);
    }
    setup(&f, 0u, 0u);
    f.respond = false;
    send_all(&f);
    enqueue_text(&f, "OK\n");
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_PARSER);
    setup(&f, 0u, 0u);
    f.respond = false;
    send_all(&f);
    enqueue_text(&f, ">");
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_PARSER);
    setup(&f, 0u, 0u);
    f.h.config.workspace.line.capacity = 1u;
    send_all(&f);
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_BUFFER_OVERFLOW);
    setup(&f, 0u, 0u);
    f.tail = true;
    send_all(&f);
    const esp8266_at_probe_result_t r = step(&f, 64u, 4u);
    assert(r.status == ESP8266_OK && r.rx_copied == 7u && r.rx_consumed == 6u);
    assert(f.h.parser.chunk_length - f.h.parser.chunk_offset == 1u);
    assert(f.chunk[f.h.parser.chunk_offset] == (uint8_t)'Z');
}

static void test_deadlines_and_io(void)
{
    fixture_t f;
    setup(&f, 0u, UINT32_MAX - 3u);
    arm(&f);
    esp8266_time_t next = 0u;
    assert(esp8266_next_deadline(&f.h, &next) == ESP8266_OK && next == 16u);
    f.rx_status = ESP8266_IO_BUSY;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_BUSY && f.tx_calls == 0u);
    f.rx_status = ESP8266_IO_OK;
    f.tx_status = ESP8266_IO_BUSY;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_BUSY && !f.h.tx_quiescence_required);
    f.tx_status = ESP8266_IO_OK;
    f.now = 15u;
    assert(step(&f, 64u, 4u).status == ESP8266_PENDING);
    assert(f.h.recovery.physical_deadline_ms == 45u);
    assert(esp8266_next_deadline(&f.h, &next) == ESP8266_OK && next == 45u);
    f.now = 45u;
    const unsigned int reads = f.rx_calls;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_TIMEOUT && f.rx_calls == reads);

    setup(&f, 0u, 0u);
    arm(&f);
    f.rx_delay = 20u;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_TIMEOUT && f.tx_calls == 0u);
    setup(&f, 0u, 0u);
    arm(&f);
    f.tx_delay = 20u;
    const esp8266_at_probe_result_t late = step(&f, 64u, 4u);
    assert(late.status == ESP8266_ERROR_TIMEOUT && late.tx_accepted == 4u &&
           f.h.tx_quiescence_required);
    setup(&f, 0u, 0u);
    send_all(&f);
    f.rx_delay = 30u;
    const esp8266_at_probe_result_t rx_late = step(&f, 64u, 4u);
    assert(rx_late.status == ESP8266_ERROR_TIMEOUT && rx_late.rx_copied == 6u);
    assert(!rx_late.rx_consumed && !rx_late.tx_accepted && !rx_late.uart_faults);
    assert(f.h.recovery.at_probe_phase == ESP8266_AT_PROBE_FAILED);
    assert(f.h.recovery.gmr_probe_phase == ESP8266_AT_PROBE_IDLE);
    setup(&f, 2u, 0u);
    f.h.recovery.deadline_ms = 5u;
    send_all(&f);
    f.now = 5u;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_TIMEOUT);

    setup(&f, 0u, 0u);
    arm(&f);
    f.faults = ESP8266_RX_OVERRUN;
    const esp8266_at_probe_result_t fault = step(&f, 0u, 4u);
    assert(fault.status == ESP8266_ERROR_DATA_LOSS && fault.uart_faults == ESP8266_RX_OVERRUN);
    assert(f.tx_calls == 0u && f.h.parser.state == ESP8266_PARSER_LOST);
    setup(&f, 0u, 0u);
    arm(&f);
    f.tx_status = ESP8266_IO_ERROR;
    const esp8266_at_probe_result_t tx_error = step(&f, 64u, 2u);
    assert(tx_error.status == ESP8266_ERROR_UART && tx_error.tx_accepted == 2u);
    assert(f.h.recovery.at_probe_offset == 2u && f.h.tx_quiescence_required);
    assert(!tx_error.rx_copied && !tx_error.rx_consumed && !tx_error.uart_faults);
    assert(f.h.recovery.at_probe_phase == ESP8266_AT_PROBE_FAILED);
    assert(f.h.recovery.gmr_probe_phase == ESP8266_AT_PROBE_IDLE);
    setup(&f, 0u, 0u);
    arm(&f);
    f.invalid_tx = true;
    const esp8266_at_probe_result_t invalid = step(&f, 64u, 4u);
    assert(invalid.status == ESP8266_ERROR_PORT && invalid.tx_accepted == 0u);
    assert(f.h.tx_quiescence_required);
}

static void test_admission(void)
{
    fixture_t f;
    assert(esp8266_bootstrap_at_step(NULL, 1u, 1u).status == ESP8266_ERROR_INVALID_ARG);
    setup(&f, 1u, 0u);
    f.h.recovery.boot_phase = ESP8266_BOOT_WAIT;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_INVALID_STATE);
    assert(f.clock_calls == 0u && f.tx_calls == 0u && f.rx_calls == 0u);
    setup(&f, 0u, 0u);
    f.h.tx_quiescence_required = true;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_INVALID_STATE);
    setup(&f, 0u, 0u);
    f.h.terminal.state = ESP8266_MAILBOX_PENDING;
    assert(esp8266_bootstrap_at_step(&f.h, 64u, 4u).status == ESP8266_ERROR_INVALID_STATE);
    setup(&f, 0u, 0u);
    f.h.config.command_table.count = 1u;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_INVALID_CONFIG);
    setup(&f, 0u, 0u);
    f.now = 100u;
    assert(step(&f, 64u, 4u).status == ESP8266_ERROR_TIMEOUT && f.tx_calls == 0u);
    setup(&f, 0u, 0u);
    arm(&f);
    const esp8266_fault_observation_t observation = {
        0u, ESP8266_ERROR_PROTOCOL, ESP8266_ERROR_SOURCE_RECOVERY
    };
    assert(esp8266_fault_latch(&f.h, &observation, 1u) == ESP8266_OK);
    esp8266_time_t next = 0u;
    assert(esp8266_next_deadline(&f.h, &next) == ESP8266_ERROR_NO_DATA);
    assert(f.h.state == ESP8266_STATE_FAULT && f.tx_calls == 0u);
}

int main(void)
{
    test_sequences();
    test_protocol();
    test_deadlines_and_io();
    test_admission();
    puts("PASS T08C2: protocol, I/O, deadline and admission guards");
    return 0;
}
