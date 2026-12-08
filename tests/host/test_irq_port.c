/**
 * @file test_irq_port.c
 * @brief Host UART interrupt model for bounded service and wire retirement.
 */
#include "esp8266_irq_port.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_irq_port_t b;
    uint8_t rx[8], tx[8], staging[3], wire[32];
    size_t wire_length;
    size_t rx_remaining;
    unsigned int pends;
    unsigned int ready_slots;
    uint32_t fault;
    bool locked;
    bool complete;
    esp8266_irq_tx_mode_t mode;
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

static esp8266_irq_rx_t read_byte(void *context)
{
    fixture_t *f = context;
    if (f->fault) {
        const uint32_t faults = f->fault;
        f->fault = 0u;
        return (esp8266_irq_rx_t){.faults = faults, .byte = 0xffu, .valid = true};
    }
    if (f->rx_remaining) {
        return (esp8266_irq_rx_t){.byte = (uint8_t)f->rx_remaining--, .valid = true};
    }
    return (esp8266_irq_rx_t){0};
}

static bool tx_ready(void *context)
{
    const fixture_t *f = context;
    return f->ready_slots != 0u;
}

static void write_byte(void *context, uint8_t byte)
{
    fixture_t *f = context;
    assert(f->ready_slots && f->wire_length < sizeof(f->wire));
    --f->ready_slots;
    f->wire[f->wire_length++] = byte;
    f->complete = false;
}

static bool tx_complete(void *context)
{
    const fixture_t *f = context;
    return f->complete;
}

static void select_tx_irq(void *context, esp8266_irq_tx_mode_t mode)
{
    fixture_t *f = context;
    f->mode = mode;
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
    f->complete = true;
    const esp8266_irq_port_config_t config = {
        .buffered = {.context = f, .enter = enter, .leave = leave, .now_ms = now_ms,
            .rx = f->rx, .rx_capacity = sizeof(f->rx), .tx = f->tx,
            .tx_capacity = sizeof(f->tx)},
        .context = f,
        .ops = {read_byte, tx_ready, write_byte, tx_complete, select_tx_irq, pend},
        .staging = f->staging, .staging_capacity = sizeof(f->staging),
        .rx_budget = budget, .tx_budget = budget
    };
    esp8266_irq_port_config_t bad = config;
    bad.staging = f->tx + 1u;
    assert(!esp8266_irq_port_init(&f->b, &bad) && !f->b.port.context);
    assert(esp8266_irq_port_init(&f->b, &config));
}

static void test_tx(size_t budget)
{
    fixture_t f;
    setup(&f, budget);
    const esp8266_port_t *p = &f.b.port;
    uint8_t input[] = "abcdef";
    assert(p->required.write_tx(p->context, input, 6u).accepted == 6u && f.pends == 1u);
    memset(input, 'x', 6u);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
    for (size_t i = 0u; i < 32u && p->optional.query_tx_idle(p->context) != ESP8266_IO_OK; ++i) {
        f.ready_slots = 1u;
        if (f.mode == ESP8266_IRQ_TX_COMPLETE) {
            const size_t before = f.wire_length;
            esp8266_irq_port_service(&f.b);
            assert(f.wire_length == before && f.mode == ESP8266_IRQ_TX_COMPLETE);
            assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
            f.complete = true;
        }
        esp8266_irq_port_service(&f.b);
    }
    assert(f.wire_length == 6u && !memcmp(f.wire, "abcdef", 6u));
    assert(f.mode == ESP8266_IRQ_TX_OFF && p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
    for (size_t i = 0u; i < sizeof(f.staging); ++i) {
        assert(!f.staging[i]);
    }
    assert(p->required.write_tx(p->context, (const uint8_t *)"z", 1u).accepted == 1u);
    assert(f.pends == 2u);
    f.ready_slots = 0u;
    esp8266_irq_port_service(&f.b);
    assert(f.mode == ESP8266_IRQ_TX_READY && f.wire_length == 6u);
    f.ready_slots = 1u;
    esp8266_irq_port_service(&f.b);
    assert(f.mode == ESP8266_IRQ_TX_COMPLETE && f.wire[6] == 'z');
    f.complete = true;
    esp8266_irq_port_service(&f.b);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
}

static void test_fault(void)
{
    fixture_t f;
    setup(&f, 3u);
    const esp8266_port_t *p = &f.b.port;
    f.rx_remaining = 5u;
    esp8266_irq_port_service(&f.b);
    assert(f.rx_remaining == 2u && f.pends == 1u);
    esp8266_irq_port_service(&f.b);
    uint8_t bytes[8];
    const esp8266_rx_result_t r = p->required.read_rx(p->context, bytes, sizeof(bytes));
    assert(r.count == 5u && !r.faults && bytes[0] == 5u && bytes[4] == 1u);
    assert(p->required.write_tx(p->context, (const uint8_t *)"abcdef", 6u).accepted == 6u);
    f.ready_slots = 1u;
    esp8266_irq_port_service(&f.b);
    assert(f.wire_length == 1u && f.mode == ESP8266_IRQ_TX_READY);
    f.fault = ESP8266_RX_OVERRUN | ESP8266_RX_PARITY;
    f.ready_slots = 3u;
    esp8266_irq_port_service(&f.b);
    assert(f.wire_length == 1u && f.mode == ESP8266_IRQ_TX_COMPLETE);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
    assert(p->required.read_rx(p->context, NULL, 0u).faults ==
        (ESP8266_RX_OVERRUN | ESP8266_RX_PARITY));
    f.complete = true;
    esp8266_irq_port_service(&f.b);
    assert(f.wire_length == 1u && f.mode == ESP8266_IRQ_TX_OFF);
    assert(p->required.read_rx(p->context, NULL, 0u).faults & ESP8266_IO_ASYNC_ERROR);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
    esp8266_irq_port_shutdown(&f.b);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
    assert(p->required.write_tx(p->context, bytes, 1u).status == ESP8266_IO_ERROR);
}

static void test_fault_before_write(void)
{
    fixture_t f;
    setup(&f, 3u);
    const esp8266_port_t *p = &f.b.port;
    assert(p->required.write_tx(p->context, (const uint8_t *)"a", 1u).accepted == 1u);
    esp8266_irq_port_service(&f.b);
    assert(f.b.ticket && !f.wire_length);
    f.fault = ESP8266_RX_FRAMING | ESP8266_RX_NOISE;
    esp8266_irq_port_service(&f.b);
    assert(!f.b.ticket && !f.wire_length && f.mode == ESP8266_IRQ_TX_OFF);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
    assert(p->required.read_rx(p->context, NULL, 0u).faults ==
        (ESP8266_RX_FRAMING | ESP8266_RX_NOISE | ESP8266_IO_ASYNC_ERROR));
}

int main(void)
{
    for (size_t budget = 1u; budget <= 4u; ++budget) {
        test_tx(budget);
    }
    test_fault();
    test_fault_before_write();
    puts("IRQ port: PASS");
    return 0;
}
