/**
 * @file test_dma_port.c
 * @brief Host tests for circular DMA evidence and TX retirement.
 */
#include "esp8266_dma_port.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_dma_port_t b;
    uint8_t rx[16], tx[16], ring[8], scratch[4], staging[4];
    uint64_t produced;
    uint64_t frontier_extra;
    unsigned int snapshots, advance_on_snapshot, advance;
    unsigned int pends, starts;
    uint32_t fault;
    bool locked, idle;
    esp8266_io_status_t start_status, poll_status;
    const uint8_t *active;
    size_t active_length;
} fixture_t;

static uintptr_t enter(void *context)
{
    fixture_t *f = context;
    assert(!f->locked);
    f->locked = true;
    return 1u;
}

static void leave(void *context, uintptr_t state)
{
    fixture_t *f = context;
    assert(f->locked && state == 1u);
    f->locked = false;
}

static uint32_t now_ms(void *context)
{
    (void)context;
    return 0u;
}

static void produce(fixture_t *f, size_t count)
{
    for (size_t i = 0u; i < count; ++i) {
        f->ring[(size_t)(f->produced % sizeof(f->ring))] = (uint8_t)f->produced;
        ++f->produced;
    }
}

static esp8266_dma_rx_snapshot_t snapshot(void *context)
{
    fixture_t *f = context;
    if (++f->snapshots == f->advance_on_snapshot) {
        produce(f, f->advance);
    }
    return (esp8266_dma_rx_snapshot_t){f->produced,
        f->produced + f->frontier_extra, f->fault};
}

static esp8266_io_status_t start_tx(void *context, const uint8_t *source, size_t length)
{
    fixture_t *f = context;
    ++f->starts;
    if (f->start_status != ESP8266_IO_BUSY) {
        f->active = source;
        f->active_length = length;
        f->idle = false;
    }
    return f->start_status;
}

static esp8266_io_status_t poll_tx(void *context)
{
    const fixture_t *f = context;
    return f->poll_status;
}

static bool tx_idle(void *context)
{
    const fixture_t *f = context;
    return f->idle;
}

static void pend(void *context)
{
    fixture_t *f = context;
    assert(!f->locked);
    ++f->pends;
}

static void setup(fixture_t *f, size_t budget)
{
    memset(f, 0, sizeof(*f));
    f->idle = true;
    f->poll_status = ESP8266_IO_BUSY;
    const esp8266_dma_port_config_t config = {
        .buffered = {.context = f, .enter = enter, .leave = leave, .now_ms = now_ms,
            .rx = f->rx, .rx_capacity = sizeof(f->rx), .tx = f->tx,
            .tx_capacity = sizeof(f->tx)},
        .context = f,
        .ops = {snapshot, start_tx, poll_tx, tx_idle, pend},
        .rx_ring = f->ring, .rx_ring_capacity = sizeof(f->ring),
        .rx_scratch = f->scratch, .rx_scratch_capacity = sizeof(f->scratch),
        .tx_staging = f->staging, .tx_staging_capacity = sizeof(f->staging),
        .rx_budget = budget, .tx_budget = budget
    };
    esp8266_dma_port_config_t bad = config;
    bad.rx_scratch = f->ring + 1u;
    assert(!esp8266_dma_port_init(&f->b, &bad) && !f->b.port.context);
    bad = config;
    bad.tx_staging = f->tx + 1u;
    assert(!esp8266_dma_port_init(&f->b, &bad) && !f->b.port.context);
    assert(esp8266_dma_port_init(&f->b, &config));
}

static void test_rx(size_t budget)
{
    fixture_t f;
    setup(&f, budget);
    const esp8266_port_t *p = &f.b.port;
    uint8_t output[8];
    for (size_t round = 0u; round < 8u; ++round) {
        const size_t count = round == 0u ? sizeof(f.ring) : 5u;
        const uint64_t first = f.produced;
        produce(&f, count);
        for (size_t i = 0u; i < count; ++i) {
            esp8266_dma_port_service(&f.b);
        }
        const esp8266_rx_result_t r = p->required.read_rx(p->context, output, sizeof(output));
        assert(r.count == count && !r.faults);
        for (size_t i = 0u; i < count; ++i) {
            assert(output[i] == (uint8_t)(first + (uint64_t)i));
        }
    }
    assert(f.b.consumed == f.produced && !p->optional.has_rx_work(p->context));
}

static void test_rx_failure(unsigned int kind)
{
    fixture_t f;
    setup(&f, 4u);
    produce(&f, 4u);
    if (kind == 0u) {
        produce(&f, 5u);
    } else if (kind == 1u) {
        f.advance_on_snapshot = 2u;
        f.advance = 5u;
    } else if (kind == 2u) {
        f.frontier_extra = 5u;
    } else if (kind == 3u) {
        f.fault = ESP8266_RX_FRAMING;
    } else if (kind == 4u) {
        esp8266_dma_port_service(&f.b);
        f.produced = 0u;
    } else {
        /* Force software ring exhaustion without a DMA lap. */
        for (size_t i = 0u; i < 4u; ++i) {
            esp8266_dma_port_service(&f.b);
            produce(&f, 4u);
        }
    }
    esp8266_dma_port_service(&f.b);
    uint8_t output[8];
    const esp8266_rx_result_t r = f.b.port.required.read_rx(&f.b, output, sizeof(output));
    assert(!r.count && r.faults && f.b.port.optional.has_rx_work(&f.b));
    if (kind <= 2u || kind == 5u) {
        assert((r.faults & (ESP8266_RX_LOSS | ESP8266_RX_OVERRUN)) ==
            (ESP8266_RX_LOSS | ESP8266_RX_OVERRUN));
    }
    if (kind <= 3u) {
        assert(!f.b.consumed && !f.b.buffered.rx.count);
    }
    assert(f.b.port.required.read_rx(&f.b, NULL, 0u).faults == r.faults);
}

static void test_tx(void)
{
    fixture_t f;
    setup(&f, 4u);
    const esp8266_port_t *p = &f.b.port;
    uint8_t input[] = "abcdef";
    assert(p->required.write_tx(p->context, input, 6u).accepted == 6u && f.pends == 1u);
    memset(input, 'x', 6u);
    f.start_status = ESP8266_IO_BUSY;
    esp8266_dma_port_service(&f.b);
    assert(f.b.ticket && !f.active && f.starts == 1u);
    f.start_status = ESP8266_IO_OK;
    esp8266_dma_port_service(&f.b);
    assert(f.active_length == 4u && !memcmp(f.active, "abcd", 4u) && f.starts == 2u);
    f.poll_status = ESP8266_IO_OK;
    esp8266_dma_port_service(&f.b);
    assert(f.b.dma_done && f.starts == 2u && !memcmp(f.active, "abcd", 4u));
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
    f.idle = true;
    f.poll_status = ESP8266_IO_BUSY;
    esp8266_dma_port_service(&f.b);
    assert(f.starts == 3u && f.active_length == 2u && !memcmp(f.active, "ef", 2u));
    f.poll_status = ESP8266_IO_OK;
    f.idle = true;
    esp8266_dma_port_service(&f.b);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
    for (size_t i = 0u; i < sizeof(f.staging); ++i) {
        assert(!f.staging[i]);
    }
}

static void test_tx_failure(unsigned int kind)
{
    fixture_t f;
    setup(&f, 4u);
    const esp8266_port_t *p = &f.b.port;
    assert(p->required.write_tx(p->context, (const uint8_t *)"abcdef", 6u).accepted == 6u);
    f.start_status = kind == 0u ? ESP8266_IO_ERROR :
        kind == 3u ? ESP8266_IO_BUSY : ESP8266_IO_OK;
    esp8266_dma_port_service(&f.b);
    if (kind == 1u) {
        f.poll_status = ESP8266_IO_ERROR;
    } else if (kind >= 2u) {
        f.fault = ESP8266_RX_LOSS;
    }
    esp8266_dma_port_service(&f.b);
    assert(f.starts == 1u);
    if (kind != 3u) {
        assert(f.b.ticket && !memcmp(f.staging, "abcd", 4u));
        assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
        f.idle = true;
        esp8266_dma_port_service(&f.b);
    }
    assert(!f.b.ticket && f.starts == 1u);
    assert(p->required.read_rx(p->context, NULL, 0u).faults & ESP8266_IO_ASYNC_ERROR);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
    esp8266_dma_port_shutdown(&f.b);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
    assert(p->required.write_tx(p->context, f.scratch, 1u).status == ESP8266_IO_ERROR);
}

int main(void)
{
    for (size_t budget = 1u; budget <= 4u; ++budget) {
        test_rx(budget);
    }
    for (unsigned int i = 0u; i < 6u; ++i) {
        test_rx_failure(i);
    }
    test_tx();
    for (unsigned int i = 0u; i < 4u; ++i) {
        test_tx_failure(i);
    }
    puts("DMA port: PASS");
    return 0;
}
