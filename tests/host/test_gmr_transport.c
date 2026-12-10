/** @file test_gmr_transport.c
 * @brief T08C3B sequential AT/GMR bootstrap tests.
 */
#include "esp8266_recovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    uint8_t line[128];
    uint8_t identity[256];
    uint8_t chunk[64];
    uint8_t rx[512];
    uint8_t wire[12];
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
static const uint8_t command[] = "AT\r\nAT+GMR\r\n";
static const char identity[] =
    "AT version:2.3.0.0(test - ESP8266 - date)\r\n"
    "SDK version:v3.4-22-gtest\r\n"
    "compile time(test):Jul 11 2021 11:09:32\r\n"
    "Bin version:2.2.0(ESP8266_1MB)\r\n";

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
    if (f->written == 4u && f->respond) {
        enqueue_text(f, "\r\nOK\r\n");
    }
    if (f->written == sizeof(f->wire) && f->respond) {
        enqueue_text(f, identity);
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
    h->config.workspace.command = (esp8266_buffer_t){f->identity, sizeof(f->identity)};
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->config.timeouts.tx_ms = 20u;
    h->config.timeouts.command_ms = 30u;
    h->config.timeouts.overall_ms = 200u;
}

static esp8266_at_probe_result_t step(fixture_t *f, size_t rx, size_t tx, bool gmr)
{
    const unsigned int reads = f->rx_calls;
    const unsigned int writes = f->tx_calls;
    const unsigned int clocks = f->clock_calls;
    const esp8266_session_id_t session = f->h.session_id;
    const bool latched = f->h.fault.latched;
    const esp8266_at_probe_result_t r = gmr ? esp8266_bootstrap_gmr_step(&f->h, rx, tx) :
        esp8266_bootstrap_at_step(&f->h, rx, tx);
    assert(f->rx_calls - reads <= 1u && f->tx_calls - writes <= 1u);
    assert(f->clock_calls - clocks <= 3u);
    assert(r.rx_copied <= rx && r.rx_consumed <= rx && r.tx_accepted <= tx);
    assert(!f->h.synchronized && f->h.session_id == session);
    assert(f->h.fault.latched == latched && f->h.next_transaction_id == 23u);
    assert(f->h.terminal.state == ESP8266_MAILBOX_EMPTY &&
           f->h.transaction.state == ESP8266_TRANSACTION_IDLE);
    return r;
}


static void finish_at(fixture_t *f, size_t rx, size_t tx)
{
    for (unsigned int i = 0u; i < 80u; ++i) {
        const esp8266_at_probe_result_t r = step(f, rx, tx, false);
        assert(r.status == ESP8266_PENDING || r.status == ESP8266_OK);
        if (r.status == ESP8266_OK) {
            assert(f->written == 4u && f->h.tx_quiescence_required);
            return;
        }
    }
    assert(false);
}

static void test_sequences(void)
{
    unsigned int cases = 0u;
    for (unsigned int owner = 0u; owner < 3u; ++owner) {
        for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
            for (size_t tx = 1u; tx <= 8u; ++tx) {
                for (size_t rx = 1u; rx <= 4u; ++rx) {
                    for (unsigned int echo = 0u; echo < 2u; ++echo) {
                        fixture_t f;
                        setup(&f, owner, wrap ? UINT32_MAX - 3u : 7u);
                        f.echo = echo != 0u;
                        finish_at(&f, rx, tx);
                        const esp8266_time_t admission = f.h.start_deadline_ms;
                        const esp8266_time_t recovery = f.h.recovery.deadline_ms;
                        assert(step(&f, rx, tx, true).status == ESP8266_PENDING);
                        assert(f.h.recovery.gmr.phase == ESP8266_GMR_COLLECTING);
                        assert(f.written == 4u);
                        assert(step(&f, 0u, tx, true).status == ESP8266_PENDING);
                        assert(step(&f, rx, 0u, true).status == ESP8266_PENDING);
                        esp8266_at_probe_result_t r = {0};
                        for (unsigned int i = 0u; i < 400u; ++i) {
                            r = step(&f, rx, tx, true);
                            assert(r.status == ESP8266_PENDING || r.status == ESP8266_OK);
                            if (r.status == ESP8266_OK) {
                                break;
                            }
                        }
                        assert(r.status == ESP8266_OK);
                        assert(f.written == sizeof(f.wire));
                        assert(memcmp(f.wire, command, sizeof(f.wire)) == 0);
                        assert(f.h.recovery.gmr_probe_phase == ESP8266_AT_PROBE_DONE);
                        assert(f.h.recovery.gmr.phase == ESP8266_GMR_DONE);
                        assert(f.h.recovery.gmr.used == sizeof(identity) - 1u);
                        assert(memcmp(f.identity, identity, sizeof(identity) - 1u) == 0);
                        assert(f.h.recovery.gmr.info.family == ESP8266_FIRMWARE_ESP_AT);
                        assert(f.h.firmware.family == ESP8266_FIRMWARE_UNKNOWN);
                        assert(f.h.profile == NULL && f.h.tx_quiescence_required);
                        assert(f.h.start_deadline_ms == admission && f.h.recovery.deadline_ms == recovery);
                        assert(step(&f, rx, tx, true).status == ESP8266_ERROR_INVALID_STATE);
                        ++cases;
                    }
                }
            }
        }
    }
    printf("PASS: %u AT/GMR sequential transport cases\n", cases);
}

static void arm(fixture_t *f)
{
    finish_at(f, 64u, 4u);
    assert(step(f, 64u, 8u, true).status == ESP8266_PENDING);
}

static void test_guards(void)
{
    fixture_t f;
    setup(&f, 0u, 0u);
    assert(step(&f, 64u, 8u, true).status == ESP8266_ERROR_INVALID_STATE);
    assert(f.written == 0u);
    arm(&f);
    enqueue_text(&f, "OK\r\n");
    const esp8266_at_probe_result_t early = step(&f, 64u, 8u, true);
    assert(early.status == ESP8266_ERROR_PROTOCOL && early.rx_copied == 4u);
    assert(!early.rx_consumed && !early.tx_accepted && !early.uart_faults);
    assert(f.written == 4u && f.h.recovery.gmr.phase == ESP8266_GMR_FAILED);
    assert(f.h.recovery.gmr_probe_phase == ESP8266_AT_PROBE_FAILED);
    assert(f.h.recovery.at_probe_phase == ESP8266_AT_PROBE_DONE);

    setup(&f, 0u, 0u);
    arm(&f);
    f.respond = false;
    assert(step(&f, 64u, 8u, true).tx_accepted == 8u);
    enqueue_text(&f, "OK\r\n");
    assert(step(&f, 64u, 8u, true).status == ESP8266_ERROR_PROTOCOL);
    assert(f.h.recovery.gmr.phase == ESP8266_GMR_FAILED);

    setup(&f, 0u, 0u);
    f.h.config.workspace.command.capacity = 8u;
    arm(&f);
    assert(step(&f, 64u, 8u, true).status == ESP8266_PENDING);
    assert(step(&f, 64u, 8u, true).status == ESP8266_ERROR_BUFFER_OVERFLOW);
    assert(!f.h.recovery.gmr.used);

    setup(&f, 0u, UINT32_MAX - 3u);
    arm(&f);
    esp8266_time_t next = 0u;
    assert(esp8266_next_deadline(&f.h, &next) == ESP8266_OK && next == 16u);
    f.rx_delay = 20u;
    assert(step(&f, 64u, 8u, true).status == ESP8266_ERROR_TIMEOUT);
    assert(f.written == 4u && f.h.recovery.gmr.phase == ESP8266_GMR_FAILED);

    setup(&f, 2u, 0u);
    arm(&f);
    f.faults = ESP8266_RX_OVERRUN;
    const esp8266_at_probe_result_t r = step(&f, 0u, 8u, true);
    assert(r.status == ESP8266_ERROR_DATA_LOSS && r.uart_faults == ESP8266_RX_OVERRUN);
    assert(f.written == 4u && f.h.recovery.gmr.phase == ESP8266_GMR_FAILED);

    setup(&f, 0u, 0u);
    arm(&f);
    f.tx_status = ESP8266_IO_ERROR;
    const esp8266_at_probe_result_t tx = step(&f, 64u, 3u, true);
    assert(tx.status == ESP8266_ERROR_UART && tx.tx_accepted == 3u);
    assert(f.h.recovery.gmr_probe_offset == 3u && f.h.recovery.gmr.phase == ESP8266_GMR_FAILED);
    assert(!tx.rx_copied && !tx.rx_consumed && !tx.uart_faults);
    assert(f.h.recovery.gmr_probe_phase == ESP8266_AT_PROBE_FAILED);
    assert(f.h.recovery.at_probe_phase == ESP8266_AT_PROBE_DONE);

    setup(&f, 0u, 0u);
    finish_at(&f, 64u, 4u);
    f.tail = true;
    assert(step(&f, 64u, 8u, true).status == ESP8266_PENDING);
    esp8266_at_probe_result_t done = {0};
    for (unsigned int i = 0u; i < 20u; ++i) {
        done = step(&f, 64u, 8u, true);
        assert(done.status == ESP8266_PENDING || done.status == ESP8266_OK);
        if (done.status == ESP8266_OK) {
            break;
        }
    }
    assert(done.status == ESP8266_OK);
    assert(f.h.parser.chunk_length - f.h.parser.chunk_offset == 1u ||
           f.read_length - f.read_offset == 1u);

    setup(&f, 0u, 0u);
    arm(&f);
    const esp8266_fault_observation_t observation = {
        0u, ESP8266_ERROR_PROTOCOL, ESP8266_ERROR_SOURCE_RECOVERY
    };
    assert(esp8266_fault_latch(&f.h, &observation, 1u) == ESP8266_OK);
    assert(esp8266_next_deadline(&f.h, &next) == ESP8266_ERROR_NO_DATA);
    assert(f.h.state == ESP8266_STATE_FAULT);
}

int main(void)
{
    test_sequences();
    test_guards();
    puts("PASS T08C3B: shared transport, identity ownership, fatal guards");
    return 0;
}
