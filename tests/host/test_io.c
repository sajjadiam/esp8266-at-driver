#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "esp8266_io.h"

/* The fake copies only the offered prefix even when returning an invalid count. */
typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    uint8_t rx[8];
    esp8266_rx_result_t rx_result;
    esp8266_tx_result_t tx_result;
    esp8266_io_status_t idle_result;
    size_t rx_calls;
    size_t tx_calls;
    size_t idle_calls;
    size_t offered;
    bool transaction_owned;
} fixture_t;

static esp8266_rx_result_t read_rx(void *context, uint8_t *destination, size_t capacity)
{
    fixture_t *f = context;
    ++f->rx_calls;
    f->offered = capacity;
    assert((destination == NULL) == (capacity == 0u));
    if (capacity) {
        assert(destination == &f->rx[1]);
        assert(capacity <= 6u);
        const size_t copied = f->rx_result.count < capacity ? f->rx_result.count : capacity;
        memset(destination, 0x5a, copied);
    }
    return f->rx_result;
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *source, size_t length)
{
    fixture_t *f = context;
    ++f->tx_calls;
    f->offered = length;
    assert(source && length && source[0] == 0x41u);
    assert(f->handle.tx_quiescence_required);
    if (f->transaction_owned) {
        assert(f->handle.transaction.wire_exposed);
    }
    return f->tx_result;
}

static esp8266_io_status_t query_idle(void *context)
{
    fixture_t *f = context;
    ++f->idle_calls;
    return f->idle_result;
}

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    f->port.context = f;
    f->port.required.read_rx = read_rx;
    f->port.required.write_tx = write_tx;
    f->port.optional.query_tx_idle = query_idle;
    f->handle.port = &f->port;
    f->handle.state = ESP8266_STATE_READY;
    f->handle.config.workspace.rx_chunk = (esp8266_buffer_t){&f->rx[1], 6u};
    f->rx[0] = f->rx[7] = 0xa5u;
}

static void test_rx_retention(void)
{
    fixture_t f;
    setup(&f);
    f.rx_result.count = 3u;
    esp8266_io_rx_result_t r = esp8266_io_rx(&f.handle, 3u);
    assert(r.status == ESP8266_OK && r.count == 3u && f.offered == 3u);
    assert(f.handle.parser.chunk_length == 3u && !f.handle.parser.chunk_offset);
    f.handle.parser.chunk_offset = 1u;
    f.rx_result.count = 0u;
    f.rx[2] = 0x21u;
    r = esp8266_io_rx(&f.handle, SIZE_MAX);
    assert(r.status == ESP8266_OK && !r.count && !f.offered && f.rx[2] == 0x21u);
    assert(f.handle.parser.chunk_offset == 1u && f.handle.parser.chunk_length == 3u);
    f.rx_result.status = ESP8266_IO_BUSY;
    r = esp8266_io_rx(&f.handle, 4u);
    assert(r.status == ESP8266_ERROR_BUSY && !f.offered);
    assert(f.handle.parser.chunk_offset == 1u && f.handle.parser.chunk_length == 3u);
    f.rx_result.status = ESP8266_IO_OK;
    f.handle.parser.chunk_offset = 3u;
    r = esp8266_io_rx(&f.handle, 0u);
    assert(r.status == ESP8266_OK && !f.offered && f.handle.parser.chunk_offset == 3u);
    f.rx_result.count = 6u;
    r = esp8266_io_rx(&f.handle, SIZE_MAX);
    assert(r.status == ESP8266_OK && r.count == 6u && f.offered == 6u);
    assert(!f.handle.parser.chunk_offset && f.handle.parser.chunk_length == 6u);
    assert(f.rx[0] == 0xa5u && f.rx[7] == 0xa5u && f.rx_calls == 5u);
}

static void test_rx_results(void)
{
    const uint32_t faults[] = {0u, ESP8266_RX_LOSS, ESP8266_RX_OVERRUN,
        ESP8266_RX_FRAMING, ESP8266_RX_NOISE, ESP8266_IO_ASYNC_ERROR,
        ESP8266_RX_PARITY, UINT32_C(0x80000000)};
    for (unsigned int state = 0u; state < 4u; ++state) {
        for (size_t count = 0u; count <= 4u; ++count) {
            for (size_t i = 0u; i < sizeof(faults) / sizeof(faults[0]); ++i) {
                fixture_t f;
                setup(&f);
                f.rx_result = (esp8266_rx_result_t){count, faults[i], (esp8266_io_status_t)state};
                f.handle.parser.frame_deadline_valid = true;
                const bool invalid = count > 3u || state == 3u ||
                    (state == ESP8266_IO_BUSY && (count || faults[i]));
                const bool lost = invalid || faults[i] || state == ESP8266_IO_ERROR;
                const esp8266_io_rx_result_t r = esp8266_io_rx(&f.handle, 3u);
                const esp8266_status_t expected = invalid ? ESP8266_ERROR_PORT : faults[i] ?
                    ESP8266_ERROR_DATA_LOSS : state == ESP8266_IO_ERROR ? ESP8266_ERROR_UART :
                    state == ESP8266_IO_BUSY ? ESP8266_ERROR_BUSY : ESP8266_OK;
                assert(r.status == expected && r.count == (invalid ? 0u : count));
                assert(r.faults == faults[i] && f.rx_calls == 1u);
                assert((f.handle.parser.state == ESP8266_PARSER_LOST) == lost);
                assert(f.handle.parser.frame_deadline_valid != lost);
                assert(f.handle.parser.chunk_length == (lost ? 0u : count));
                assert(f.rx[0] == 0xa5u && f.rx[7] == 0xa5u);
            }
        }
    }
}

static void test_rx_status_only_loss(void)
{
    fixture_t f;
    setup(&f);
    f.handle.parser.chunk_length = 4u;
    f.handle.parser.chunk_offset = 1u;
    f.handle.parser.state = ESP8266_PARSER_BINARY;
    f.handle.parser.frame_remaining = 8u;
    f.rx_result.faults = ESP8266_IO_ASYNC_ERROR;
    esp8266_io_rx_result_t r = esp8266_io_rx(&f.handle, 4u);
    assert(r.status == ESP8266_ERROR_DATA_LOSS && !f.offered);
    assert(!f.handle.parser.chunk_length && !f.handle.parser.chunk_offset);
    assert(f.handle.parser.state == ESP8266_PARSER_LOST && f.handle.parser.frame_remaining == 8u);
    f.rx_result.faults = 0u;
    r = esp8266_io_rx(&f.handle, 4u);
    assert(r.status == ESP8266_ERROR_SYNC_LOST && !f.offered && !r.count);
    f.rx_result.count = 1u;
    r = esp8266_io_rx(&f.handle, 0u);
    assert(r.status == ESP8266_ERROR_PORT && !r.count);
}

static void test_tx_results(void)
{
    const uint8_t data[] = {0x41u, 0x42u, 0x43u, 0x44u};
    const esp8266_const_buffer_t span = {data, sizeof(data)};
    for (unsigned int old = 0u; old < 4u; ++old) {
        for (unsigned int state = 0u; state < 4u; ++state) {
            for (size_t count = 0u; count <= 4u; ++count) {
                fixture_t f;
                setup(&f);
                f.transaction_owned = true;
                f.handle.terminal.state = ESP8266_MAILBOX_RESERVED;
                f.handle.transaction.state = ESP8266_TRANSACTION_COMMAND_TX;
                f.handle.tx_quiescence_required = (old & 1u) != 0u;
                f.handle.transaction.wire_exposed = (old & 2u) != 0u;
                f.tx_result = (esp8266_tx_result_t){count, (esp8266_io_status_t)state};
                const bool invalid = count > 3u || state == 3u ||
                    (state == ESP8266_IO_BUSY && count);
                const bool restore = state == ESP8266_IO_BUSY && !count;
                const esp8266_io_tx_result_t r = esp8266_io_tx(&f.handle, &span, 3u, true);
                const esp8266_status_t expected = invalid ? ESP8266_ERROR_PORT :
                    state == ESP8266_IO_ERROR ? ESP8266_ERROR_UART :
                    count ? ESP8266_OK : ESP8266_ERROR_BUSY;
                assert(r.status == expected && r.accepted == (invalid ? 0u : count));
                assert(f.handle.tx_quiescence_required == (!restore || (old & 1u) != 0u));
                assert(f.handle.transaction.wire_exposed == (!restore || (old & 2u) != 0u));
                assert(f.tx_calls == 1u && f.offered == 3u);
                assert(!f.handle.transaction.command_offset && !f.handle.transaction.payload_offset);
            }
        }
    }
}

static void test_tx_quiescence(void)
{
    fixture_t f;
    setup(&f);
    assert(esp8266_io_tx_quiesce(&f.handle) == ESP8266_OK && !f.idle_calls);
    f.handle.tx_quiescence_required = f.handle.transaction.wire_exposed = true;
    assert(esp8266_io_tx_quiesce(&f.handle) == ESP8266_ERROR_UNSUPPORTED && !f.idle_calls);
    f.port.capabilities = ESP8266_HW_TX_QUIESCENCE;
    for (unsigned int state = 1u; state <= 3u; ++state) {
        f.idle_result = (esp8266_io_status_t)state;
        assert(esp8266_io_tx_quiesce(&f.handle) == (state == 1u ?
            ESP8266_ERROR_BUSY : ESP8266_ERROR_PORT));
        assert(f.handle.tx_quiescence_required && f.handle.transaction.wire_exposed);
    }
    f.idle_result = ESP8266_IO_OK;
    assert(esp8266_io_tx_quiesce(&f.handle) == ESP8266_OK && f.idle_calls == 4u);
    assert(!f.handle.tx_quiescence_required && f.handle.transaction.wire_exposed);
}

static void test_admission(void)
{
    fixture_t f;
    setup(&f);
    const uint8_t data[] = {0x41u};
    const esp8266_const_buffer_t span = {data, sizeof(data)};
    assert(esp8266_io_rx(NULL, 1u).status == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_io_tx(NULL, &span, 1u, false).status == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_io_tx_quiesce(NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_io_tx(&f.handle, &span, 0u, false).status == ESP8266_ERROR_NO_DATA);
    assert(esp8266_io_tx(&f.handle, &span, 1u, true).status == ESP8266_ERROR_INVALID_STATE);
    f.handle.terminal.state = ESP8266_MAILBOX_RESERVED;
    assert(esp8266_io_tx(&f.handle, &span, 1u, false).status == ESP8266_ERROR_INVALID_STATE);
    f.handle.terminal.state = ESP8266_MAILBOX_PENDING;
    assert(esp8266_io_tx(&f.handle, &span, 1u, false).status == ESP8266_ERROR_INVALID_STATE);
    f.handle.terminal.state = ESP8266_MAILBOX_RESERVED;
    f.handle.transaction.state = ESP8266_TRANSACTION_WAIT_RESPONSE;
    assert(esp8266_io_tx(&f.handle, &span, 1u, true).status == ESP8266_ERROR_INVALID_STATE);
    f.handle.parser.chunk_offset = 1u;
    assert(esp8266_io_rx(&f.handle, 1u).status == ESP8266_ERROR_INVALID_STATE);
    assert(!f.rx_calls && !f.tx_calls && !f.idle_calls);
    f.handle.terminal.state = ESP8266_MAILBOX_EMPTY;
    f.tx_result.accepted = 1u;
    assert(esp8266_io_tx(&f.handle, &span, SIZE_MAX, false).accepted == 1u);
    assert(f.handle.tx_quiescence_required && !f.handle.transaction.wire_exposed);
    f.handle.parser.state = ESP8266_PARSER_LOST;
    assert(esp8266_io_tx(&f.handle, &span, 1u, false).status == ESP8266_ERROR_INVALID_STATE);
    assert(f.tx_calls == 1u);
}

int main(void)
{
    test_rx_retention();
    test_rx_results();
    test_rx_status_only_loss();
    test_tx_results();
    test_tx_quiescence();
    test_admission();
    puts("T01 IO PASS (160 RX + 80 TX result combinations)");
    return 0;
}
