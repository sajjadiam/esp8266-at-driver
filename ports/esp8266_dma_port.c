/**
 * @file esp8266_dma_port.c
 * @brief Qualified circular RX and physically retired TX DMA batches.
 */
#include "esp8266_dma_port.h"
#include "esp8266_span.h"

static esp8266_rx_result_t esp8266_dma_read_rx(
    void *context, uint8_t *destination, size_t capacity)
{
    esp8266_dma_port_t *b = context;
    return b->buffered.port.required.read_rx(&b->buffered, destination, capacity);
}

static esp8266_tx_result_t esp8266_dma_write_tx(
    void *context, const uint8_t *source, size_t length)
{
    esp8266_dma_port_t *b = context;
    const esp8266_tx_result_t r =
        b->buffered.port.required.write_tx(&b->buffered, source, length);
    if (r.accepted) {
        b->config.ops.pend(b->config.context);
    }
    return r;
}

static uint32_t esp8266_dma_now_ms(void *context)
{
    esp8266_dma_port_t *b = context;
    return b->buffered.port.required.now_ms(&b->buffered);
}

static bool esp8266_dma_has_rx_work(void *context)
{
    esp8266_dma_port_t *b = context;
    return b->buffered.port.optional.has_rx_work(&b->buffered);
}

static esp8266_io_status_t esp8266_dma_query_tx_idle(void *context)
{
    esp8266_dma_port_t *b = context;
    return b->buffered.port.optional.query_tx_idle(&b->buffered);
}

bool esp8266_dma_port_init(
    esp8266_dma_port_t *backend, const esp8266_dma_port_config_t *config)
{
    if (!backend || !config || !config->rx_ring || !config->rx_ring_capacity ||
        !config->rx_scratch || !config->rx_scratch_capacity ||
        !config->tx_staging || !config->tx_staging_capacity ||
        !config->rx_budget || !config->tx_budget ||
        !config->ops.rx_snapshot || !config->ops.start_tx || !config->ops.poll_tx ||
        !config->ops.tx_idle || !config->ops.pend) {
        return false;
    }
    const volatile uint8_t *const buffers[] = {config->rx_ring, config->rx_scratch,
        config->tx_staging, config->buffered.rx, config->buffered.tx};
    const size_t capacities[] = {config->rx_ring_capacity, config->rx_scratch_capacity,
        config->tx_staging_capacity, config->buffered.rx_capacity, config->buffered.tx_capacity};
    for (size_t i = 0u; i < sizeof(buffers) / sizeof(buffers[0]); ++i) {
        if (!esp8266_span_disjoint(buffers[i], capacities[i], backend, sizeof(*backend))) {
            return false;
        }
        for (size_t j = 0u; j < i; ++j) {
            if (!esp8266_span_disjoint(buffers[i], capacities[i], buffers[j], capacities[j])) {
                return false;
            }
        }
    }
    if (!esp8266_buffered_port_init(&backend->buffered, &config->buffered)) {
        return false;
    }
    backend->config = *config;
    backend->consumed = 0u;
    backend->observed = 0u;
    backend->ticket = 0u;
    backend->tx_length = 0u;
    backend->started = false;
    backend->dma_done = false;
    backend->failed = false;
    backend->port = (esp8266_port_t){
        .context = backend,
        .required = {esp8266_dma_read_rx, esp8266_dma_write_tx, esp8266_dma_now_ms},
        .optional = {.query_tx_idle = esp8266_dma_query_tx_idle,
                     .has_rx_work = esp8266_dma_has_rx_work},
        .capabilities = ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_NOTIFICATION
    };
    return true;
}

static void esp8266_dma_erase(uint8_t *data, size_t length)
{
    volatile uint8_t *p = data;
    for (size_t i = 0u; i < length; ++i) {
        p[i] = 0u;
    }
}

/* Compare against the pre-copy consumer, including writes not yet committed. */
static bool esp8266_dma_rx_valid(esp8266_dma_port_t *b, esp8266_dma_rx_snapshot_t s)
{
    uint32_t faults = s.faults;
    if (s.committed < b->observed || s.committed < b->consumed ||
        s.frontier < s.committed) {
        faults |= ESP8266_RX_LOSS;
    } else if (s.frontier - b->consumed > (uint64_t)b->config.rx_ring_capacity) {
        faults |= ESP8266_RX_LOSS | ESP8266_RX_OVERRUN;
    }
    if (faults) {
        esp8266_buffered_port_fault(&b->buffered, faults);
        return false;
    }
    b->observed = s.committed;
    return true;
}

static void esp8266_dma_rx(esp8266_dma_port_t *b)
{
    const esp8266_dma_rx_snapshot_t before = b->config.ops.rx_snapshot(b->config.context);
    if (!esp8266_dma_rx_valid(b, before)) {
        return;
    }
    const uint64_t available = before.committed - b->consumed;
    size_t count = b->config.rx_budget < b->config.rx_scratch_capacity ?
        b->config.rx_budget : b->config.rx_scratch_capacity;
    if (available < (uint64_t)count) {
        count = (size_t)available;
    }
    if (!count) {
        return;
    }
    size_t at = (size_t)(b->consumed % (uint64_t)b->config.rx_ring_capacity);
    for (size_t i = 0u; i < count; ++i) {
        b->config.rx_scratch[i] = b->config.rx_ring[at];
        if (++at == b->config.rx_ring_capacity) {
            at = 0u;
        }
    }
    const esp8266_dma_rx_snapshot_t after = b->config.ops.rx_snapshot(b->config.context);
    if (esp8266_dma_rx_valid(b, after)) {
        const size_t accepted = esp8266_buffered_port_rx_push(
            &b->buffered, b->config.rx_scratch, count);
        b->consumed += (uint64_t)accepted;
        if (accepted == count && after.committed > b->consumed) {
            b->config.ops.pend(b->config.context);
        }
    }
    esp8266_dma_erase(b->config.rx_scratch, count);
}

static void esp8266_dma_retire(esp8266_dma_port_t *b)
{
    esp8266_dma_erase(b->config.tx_staging, b->tx_length);
    if (!esp8266_buffered_port_tx_finish(&b->buffered, b->ticket, !b->failed)) {
        esp8266_buffered_port_fault(&b->buffered, ESP8266_IO_ASYNC_ERROR);
    }
    b->ticket = 0u;
    b->tx_length = 0u;
    b->started = false;
    b->dma_done = false;
    b->failed = false;
}

void esp8266_dma_port_service(esp8266_dma_port_t *b)
{
    const esp8266_dma_ops_t *ops = &b->config.ops;
    void *context = b->config.context;
    esp8266_rx_result_t r = b->buffered.port.required.read_rx(&b->buffered, NULL, 0u);
    if (!r.faults) {
        esp8266_dma_rx(b);
        r = b->buffered.port.required.read_rx(&b->buffered, NULL, 0u);
    }
    if (b->ticket && r.faults) {
        b->failed = true;
    }
    if (b->ticket && b->started) {
        if (!b->dma_done) {
            const esp8266_io_status_t status = ops->poll_tx(context);
            if (status == ESP8266_IO_OK) {
                b->dma_done = true;
            } else if (status != ESP8266_IO_BUSY) {
                b->failed = true;
                esp8266_buffered_port_fault(&b->buffered, ESP8266_IO_ASYNC_ERROR);
            }
        }
        if ((!b->dma_done && !b->failed) || !ops->tx_idle(context)) {
            return;
        }
        esp8266_dma_retire(b);
        /* Reobserve sticky faults, including failures latched during retirement. */
        r = b->buffered.port.required.read_rx(&b->buffered, NULL, 0u);
    }
    if (b->ticket && b->failed) {
        /* BUSY start never transferred ownership to hardware. */
        esp8266_dma_retire(b);
        return;
    }
    if (!b->ticket && !r.faults) {
        const size_t limit = b->config.tx_budget < b->config.tx_staging_capacity ?
            b->config.tx_budget : b->config.tx_staging_capacity;
        const esp8266_buffered_tx_staging_t staging = {
            .data = b->config.tx_staging, .capacity = limit
        };
        b->tx_length = esp8266_buffered_port_tx_take(&b->buffered, &staging, &b->ticket);
    }
    if (!b->ticket) {
        return;
    }
    const esp8266_io_status_t status = ops->start_tx(context, b->config.tx_staging, b->tx_length);
    if (status == ESP8266_IO_BUSY) {
        return;
    }
    b->started = true;
    if (status != ESP8266_IO_OK) {
        b->failed = true;
        esp8266_buffered_port_fault(&b->buffered, ESP8266_IO_ASYNC_ERROR);
    }
}

void esp8266_dma_port_shutdown(esp8266_dma_port_t *b)
{
    esp8266_dma_erase(b->config.rx_scratch, b->config.rx_scratch_capacity);
    esp8266_dma_erase(b->config.tx_staging, b->config.tx_staging_capacity);
    esp8266_buffered_port_tx_shutdown(&b->buffered);
    b->ticket = 0u;
    b->tx_length = 0u;
    b->started = false;
    b->dma_done = false;
    b->failed = false;
}

bool esp8266_dma_port_rearm(esp8266_dma_port_t *b)
{
    if (b->ticket || !esp8266_buffered_port_rearm(&b->buffered)) {
        return false;
    }
    esp8266_dma_erase(b->config.rx_scratch, b->config.rx_scratch_capacity);
    esp8266_dma_erase(b->config.tx_staging, b->config.tx_staging_capacity);
    b->consumed = 0u;
    b->observed = 0u;
    b->tx_length = 0u;
    b->started = false;
    b->dma_done = false;
    b->failed = false;
    return true;
}
