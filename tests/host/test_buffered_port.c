/**
 * @file test_buffered_port.c
 * @brief Host tests for the optional UART queue backend.
 */
#include "esp8266_buffered_port.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned int entered;
    unsigned int left;
    bool locked;
    uint32_t now;
} fixture_t;

static uintptr_t enter(void *context)
{
    fixture_t *f = context;
    assert(!f->locked);
    f->locked = true;
    ++f->entered;
    return (uintptr_t)f->entered;
}

static void leave(void *context, uintptr_t state)
{
    fixture_t *f = context;
    assert(f->locked && state == (uintptr_t)f->entered);
    f->locked = false;
    ++f->left;
}

static uint32_t now_ms(void *context)
{
    const fixture_t *f = context;
    assert(!f->locked);
    return f->now;
}

static void test_queue(size_t capacity)
{
    fixture_t f = {.now = UINT32_MAX};
    uint8_t rx[17] = {0}, tx[17] = {0}, copy[17] = {0};
    uint8_t input[17];
    for (size_t i = 0u; i < sizeof(input); ++i) {
        input[i] = (uint8_t)(i + 1u);
    }
    const esp8266_buffered_port_config_t config = {
        .context = &f, .enter = enter, .leave = leave, .now_ms = now_ms,
        .rx = rx, .rx_capacity = capacity, .tx = tx, .tx_capacity = capacity
    };
    esp8266_buffered_port_t b;
    assert(esp8266_buffered_port_init(&b, &config));
    const esp8266_port_t *p = &b.port;
    assert(p->capabilities == (ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_NOTIFICATION));
    assert(p->required.now_ms(p->context) == UINT32_MAX);
    ++f.now;
    assert(p->required.now_ms(p->context) == 0u);
    assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
    assert(!p->optional.has_rx_work(p->context));
    for (size_t round = 0u; round < capacity + 2u; ++round) {
        assert(esp8266_buffered_port_rx_push(&b, input, capacity) == capacity);
        assert(p->optional.has_rx_work(p->context));
        esp8266_rx_result_t r = p->required.read_rx(p->context, NULL, 0u);
        assert(r.status == ESP8266_IO_OK && !r.count && !r.faults);
        r = p->required.read_rx(p->context, copy, 1u);
        assert(r.count == 1u && copy[0] == input[0]);
        assert(esp8266_buffered_port_rx_push(&b, input, 1u) == 1u);
        r = p->required.read_rx(p->context, copy, capacity);
        assert(r.count == capacity && !r.faults &&
            !memcmp(copy, input + 1u, capacity - 1u) && copy[capacity - 1u] == input[0]);
        assert(!p->optional.has_rx_work(p->context));

        esp8266_tx_result_t w = p->required.write_tx(p->context, input, capacity + 1u);
        assert(w.status == ESP8266_IO_OK && w.accepted == capacity);
        w = p->required.write_tx(p->context, input, 1u);
        assert(w.status == ESP8266_IO_BUSY && !w.accepted);
        uint32_t ticket = 0u;
        assert(esp8266_buffered_port_tx_take(&b,
            &(const esp8266_buffered_tx_staging_t){.data = copy, .capacity = 1u}, &ticket) == 1u);
        assert(ticket && copy[0] == input[0]);
        assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
        uint32_t other = 0u;
        assert(!esp8266_buffered_port_tx_take(&b,
            &(const esp8266_buffered_tx_staging_t){.data = copy, .capacity = capacity}, &other) && !other);
        assert(!esp8266_buffered_port_tx_finish(&b, ticket + 1u, true));
        assert(p->required.write_tx(p->context, input, 1u).accepted == 1u);
        assert(esp8266_buffered_port_tx_finish(&b, ticket, true));
        assert(!esp8266_buffered_port_tx_finish(&b, ticket, true));
        assert(esp8266_buffered_port_tx_take(&b,
            &(const esp8266_buffered_tx_staging_t){.data = copy, .capacity = capacity}, &other) == capacity);
        assert(other != ticket && !memcmp(copy, input + 1u, capacity - 1u) &&
            copy[capacity - 1u] == input[0]);
        /* Queue is now empty but old data may still reach the UART. */
        assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
        assert(esp8266_buffered_port_tx_finish(&b, other, true));
        assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_OK);
    }
    assert(esp8266_buffered_port_rx_push(&b, input, capacity + 1u) == capacity);
    esp8266_buffered_port_fault(&b, ESP8266_RX_FRAMING);
    const uint32_t faults = ESP8266_RX_LOSS | ESP8266_RX_OVERRUN | ESP8266_RX_FRAMING;
    for (size_t i = 0u; i < 2u; ++i) {
        const esp8266_rx_result_t r = p->required.read_rx(p->context, NULL, 0u);
        assert(!r.count && r.faults == faults && p->optional.has_rx_work(p->context));
    }
    assert(!esp8266_buffered_port_rx_push(&b, input, 1u));
    assert(p->required.write_tx(p->context, input, 1u).status == ESP8266_IO_ERROR);
    assert(!f.locked && f.entered == f.left);
}

static void test_copy_and_failure(void)
{
    fixture_t f = {0};
    uint8_t rx[3], tx[3], copy[3], input[] = "abc";
    const esp8266_buffered_port_config_t config = {
        .context = &f, .enter = enter, .leave = leave, .now_ms = now_ms,
        .rx = rx, .rx_capacity = sizeof(rx), .tx = tx, .tx_capacity = sizeof(tx)
    };
    esp8266_buffered_port_t b;
    assert(esp8266_buffered_port_init(&b, &config));
    assert(b.port.required.write_tx(&b, input, 3u).accepted == 3u);
    memset(input, 'x', 3u);
    uint32_t ticket = 99u;
    memset(copy, 0xA5, sizeof(copy));
    const esp8266_buffered_tx_staging_t staging = {copy, sizeof(copy)};
    const esp8266_buffered_tx_staging_t empty = {copy, 0u};
    const esp8266_buffered_tx_staging_t invalid = {NULL, sizeof(copy)};
    const size_t entered = f.entered;
    assert(!esp8266_buffered_port_tx_take(NULL, &staging, &ticket));
    assert(!esp8266_buffered_port_tx_take(&b, NULL, &ticket));
    assert(!esp8266_buffered_port_tx_take(&b, &empty, &ticket));
    assert(!esp8266_buffered_port_tx_take(&b, &invalid, &ticket));
    assert(!esp8266_buffered_port_tx_take(&b, &staging, NULL));
    assert(ticket == 99u && b.tx.count == 3u && b.next_ticket == 1u);
    assert(!b.active_ticket && f.entered == entered);
    assert(copy[0] == UINT8_C(0xA5) && copy[1] == UINT8_C(0xA5) &&
        copy[2] == UINT8_C(0xA5));
    ticket = 0u;
    assert(esp8266_buffered_port_tx_take(&b,
        &(const esp8266_buffered_tx_staging_t){.data = copy, .capacity = 1u}, &ticket) == 1u && copy[0] == 'a');
    assert(esp8266_buffered_port_tx_finish(&b, ticket, false));
    assert(b.port.required.read_rx(&b, NULL, 0u).faults == ESP8266_IO_ASYNC_ERROR);
    assert(b.port.optional.query_tx_idle(&b) == ESP8266_IO_BUSY);
    assert(!esp8266_buffered_port_tx_take(&b,
        &(const esp8266_buffered_tx_staging_t){.data = copy, .capacity = sizeof(copy)}, &ticket));
    esp8266_buffered_port_tx_shutdown(&b);
    assert(b.port.optional.query_tx_idle(&b) == ESP8266_IO_OK);
    assert(!tx[0] && !tx[1] && !tx[2]);
    assert(b.port.required.write_tx(&b, input, 1u).status == ESP8266_IO_ERROR);

    assert(esp8266_buffered_port_init(&b, &config));
    b.next_ticket = UINT32_MAX;
    assert(b.port.required.write_tx(&b, input, 2u).accepted == 2u);
    assert(esp8266_buffered_port_tx_take(&b,
        &(const esp8266_buffered_tx_staging_t){.data = copy, .capacity = 1u}, &ticket) == 1u && ticket == UINT32_MAX);
    assert(esp8266_buffered_port_tx_finish(&b, ticket, true));
    assert(!esp8266_buffered_port_tx_take(&b,
        &(const esp8266_buffered_tx_staging_t){.data = copy, .capacity = 1u}, &ticket));
    assert(b.port.required.read_rx(&b, NULL, 0u).faults == ESP8266_IO_ASYNC_ERROR);
    esp8266_buffered_port_tx_shutdown(&b);
    assert(!f.locked && f.entered == f.left);
}

int main(void)
{
    for (size_t capacity = 1u; capacity <= 16u; ++capacity) {
        test_queue(capacity);
    }
    test_copy_and_failure();
    {
        fixture_t f = {0};
        uint8_t memory[16];
        esp8266_buffered_port_t b = {0};
        esp8266_buffered_port_config_t config = {
            .context = &f, .enter = enter, .leave = leave, .now_ms = now_ms,
            .rx = memory, .rx_capacity = 8u, .tx = memory + 7u, .tx_capacity = 8u
        };
        assert(!esp8266_buffered_port_init(&b, &config) && !b.port.context);
        config.tx = memory + 8u;
        assert(esp8266_buffered_port_init(&b, &config));
        config.tx = (uint8_t *)&b;
        assert(!esp8266_buffered_port_init(&b, &config));
        assert(b.port.context == &b && b.tx.data == memory + 8u);
    }
    puts("buffered port: PASS");
    return 0;
}
