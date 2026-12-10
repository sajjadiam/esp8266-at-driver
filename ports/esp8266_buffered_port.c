/**
 * @file esp8266_buffered_port.c
 * @brief Bounded copy-accept UART backend with explicit physical TX retirement.
 */
#include "esp8266_buffered_port.h"
#include "esp8266_span.h"

/* Queue geometry is established at init; wrap without integer addition overflow. */
static size_t esp8266_buffered_write(
    esp8266_buffered_queue_t *queue, const uint8_t *source, size_t length)
{
    const size_t free = queue->capacity - queue->count;
    const size_t count = length < free ? length : free;
    for (size_t i = 0u; i < count; ++i) {
        queue->data[queue->write] = source[i];
        if (++queue->write == queue->capacity) {
            queue->write = 0u;
        }
    }
    queue->count += count;
    return count;
}

static size_t esp8266_buffered_read(
    esp8266_buffered_queue_t *queue, uint8_t *destination, size_t capacity)
{
    const size_t count = capacity < queue->count ? capacity : queue->count;
    for (size_t i = 0u; i < count; ++i) {
        destination[i] = queue->data[queue->read];
        queue->data[queue->read] = 0u;
        if (++queue->read == queue->capacity) {
            queue->read = 0u;
        }
    }
    queue->count -= count;
    return count;
}

static esp8266_rx_result_t esp8266_buffered_read_rx(
    void *context, uint8_t *destination, size_t capacity)
{
    esp8266_buffered_port_t *b = context;
    const uintptr_t state = b->config.enter(b->config.context);
    esp8266_rx_result_t result = {.faults = b->faults};
    if (!result.faults) {
        result.count = esp8266_buffered_read(&b->rx, destination, capacity);
    }
    b->config.leave(b->config.context, state);
    return result;
}

static esp8266_tx_result_t esp8266_buffered_write_tx(
    void *context, const uint8_t *source, size_t length)
{
    esp8266_buffered_port_t *b = context;
    const uintptr_t state = b->config.enter(b->config.context);
    esp8266_tx_result_t result = {.status = ESP8266_IO_ERROR};
    if (!b->faults) {
        result.accepted = esp8266_buffered_write(&b->tx, source, length);
        result.status = result.accepted ? ESP8266_IO_OK : ESP8266_IO_BUSY;
    }
    b->config.leave(b->config.context, state);
    return result;
}

static uint32_t esp8266_buffered_now_ms(void *context)
{
    const esp8266_buffered_port_t *b = context;
    return b->config.now_ms(b->config.context);
}

static esp8266_io_status_t esp8266_buffered_query_tx_idle(void *context)
{
    esp8266_buffered_port_t *b = context;
    const uintptr_t state = b->config.enter(b->config.context);
    const bool idle = !b->tx.count && !b->active_ticket;
    b->config.leave(b->config.context, state);
    return idle ? ESP8266_IO_OK : ESP8266_IO_BUSY;
}

static bool esp8266_buffered_has_rx_work(void *context)
{
    esp8266_buffered_port_t *b = context;
    const uintptr_t state = b->config.enter(b->config.context);
    const bool pending = b->rx.count || b->faults;
    b->config.leave(b->config.context, state);
    return pending;
}

/* =========================================================================
 * Optional port initialization
 * ========================================================================= */
bool esp8266_buffered_port_init(
    esp8266_buffered_port_t *backend,
    const esp8266_buffered_port_config_t *config)
{
    if (!backend || !config || !config->enter || !config->leave || !config->now_ms ||
        !config->rx || !config->rx_capacity || !config->tx || !config->tx_capacity ||
        !esp8266_span_disjoint(config->rx, config->rx_capacity, config->tx, config->tx_capacity) ||
        !esp8266_span_disjoint(config->rx, config->rx_capacity, backend, sizeof(*backend)) ||
        !esp8266_span_disjoint(config->tx, config->tx_capacity, backend, sizeof(*backend))) {
        return false;
    }
    *backend = (esp8266_buffered_port_t){
        .port = {
            .context = backend,
            .required = {esp8266_buffered_read_rx, esp8266_buffered_write_tx,
                         esp8266_buffered_now_ms},
            .optional = {.query_tx_idle = esp8266_buffered_query_tx_idle,
                         .has_rx_work = esp8266_buffered_has_rx_work},
            .capabilities = ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_NOTIFICATION
        },
        .config = *config,
        .rx = {.data = config->rx, .capacity = config->rx_capacity},
        .tx = {.data = config->tx, .capacity = config->tx_capacity},
        .next_ticket = 1u
    };
    return true;
}

size_t esp8266_buffered_port_rx_push(
    esp8266_buffered_port_t *backend, const uint8_t *source, size_t length)
{
    const uintptr_t state = backend->config.enter(backend->config.context);
    size_t count = 0u;
    if (!backend->faults) {
        count = esp8266_buffered_write(&backend->rx, source, length);
        if (count != length) {
            backend->faults |= ESP8266_RX_LOSS | ESP8266_RX_OVERRUN;
        }
    }
    backend->config.leave(backend->config.context, state);
    return count;
}

void esp8266_buffered_port_fault(esp8266_buffered_port_t *backend, uint32_t faults)
{
    const uintptr_t state = backend->config.enter(backend->config.context);
    backend->faults |= faults;
    backend->config.leave(backend->config.context, state);
}

size_t esp8266_buffered_port_tx_take(
    esp8266_buffered_port_t *backend,
    const esp8266_buffered_tx_staging_t *staging,
    uint32_t *ticket
)
{
    if (!backend || !staging || !staging->data || !staging->capacity || !ticket) {
        return 0u;
    }
    const uintptr_t state = backend->config.enter(backend->config.context);
    size_t count = 0u;
    if (!backend->faults && !backend->active_ticket && backend->tx.count) {
        if (!backend->next_ticket) {
            backend->faults |= ESP8266_IO_ASYNC_ERROR;
        } else {
            count = esp8266_buffered_read(&backend->tx, staging->data, staging->capacity);
            backend->active_ticket = backend->next_ticket++;
            *ticket = backend->active_ticket;
        }
    }
    backend->config.leave(backend->config.context, state);
    return count;
}

bool esp8266_buffered_port_tx_finish(
    esp8266_buffered_port_t *backend, uint32_t ticket, bool success)
{
    const uintptr_t state = backend->config.enter(backend->config.context);
    const bool matched = ticket && ticket == backend->active_ticket;
    if (matched) {
        backend->active_ticket = 0u;
        if (!success) {
            backend->faults |= ESP8266_IO_ASYNC_ERROR;
        }
    }
    backend->config.leave(backend->config.context, state);
    return matched;
}

void esp8266_buffered_port_tx_shutdown(esp8266_buffered_port_t *backend)
{
    const uintptr_t state = backend->config.enter(backend->config.context);
    while (backend->tx.count) {
        uint8_t discarded;
        (void)esp8266_buffered_read(&backend->tx, &discarded, 1u);
    }
    backend->active_ticket = 0u;
    backend->faults |= ESP8266_IO_ASYNC_ERROR;
    backend->config.leave(backend->config.context, state);
}

bool esp8266_buffered_port_rearm(esp8266_buffered_port_t *backend)
{
    const uintptr_t state = backend->config.enter(backend->config.context);
    const bool ready = !backend->active_ticket && !backend->tx.count &&
        backend->next_ticket != 0u;
    if (ready) {
        volatile uint8_t *rx = backend->rx.data;
        volatile uint8_t *tx = backend->tx.data;
        for (size_t i = 0u; i < backend->rx.capacity; ++i) {
            rx[i] = 0u;
        }
        for (size_t i = 0u; i < backend->tx.capacity; ++i) {
            tx[i] = 0u;
        }
        backend->rx.read = backend->rx.write = backend->rx.count = 0u;
        backend->tx.read = backend->tx.write = backend->tx.count = 0u;
        backend->faults = 0u;
    }
    backend->config.leave(backend->config.context, state);
    return ready;
}
