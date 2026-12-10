/**
 * @file esp8266_irq_port.c
 * @brief Bounded RX/TXE/TC interrupt service with explicit TX ownership.
 */
#include "esp8266_irq_port.h"
#include "esp8266_span.h"

/* Owner callbacks delegate queue ownership; a software pend closes the idle race. */
static esp8266_rx_result_t esp8266_irq_read_rx(
    void *context, uint8_t *destination, size_t capacity)
{
    esp8266_irq_port_t *b = context;
    return b->buffered.port.required.read_rx(&b->buffered, destination, capacity);
}

static esp8266_tx_result_t esp8266_irq_write_tx(
    void *context, const uint8_t *source, size_t length)
{
    esp8266_irq_port_t *b = context;
    const esp8266_tx_result_t result =
        b->buffered.port.required.write_tx(&b->buffered, source, length);
    if (result.accepted) {
        b->config.ops.pend(b->config.context);
    }
    return result;
}

static uint32_t esp8266_irq_now_ms(void *context)
{
    esp8266_irq_port_t *b = context;
    return b->buffered.port.required.now_ms(&b->buffered);
}

static bool esp8266_irq_has_rx_work(void *context)
{
    esp8266_irq_port_t *b = context;
    return b->buffered.port.optional.has_rx_work(&b->buffered);
}

static esp8266_io_status_t esp8266_irq_query_tx_idle(void *context)
{
    esp8266_irq_port_t *b = context;
    return b->buffered.port.optional.query_tx_idle(&b->buffered);
}

bool esp8266_irq_port_init(
    esp8266_irq_port_t *backend, const esp8266_irq_port_config_t *config)
{
    if (!backend || !config || !config->staging || !config->staging_capacity ||
        !config->rx_budget || !config->tx_budget ||
        !esp8266_span_disjoint(config->staging, config->staging_capacity,
                                config->buffered.rx, config->buffered.rx_capacity) ||
        !esp8266_span_disjoint(config->staging, config->staging_capacity,
                                config->buffered.tx, config->buffered.tx_capacity) ||
        !esp8266_span_disjoint(config->staging, config->staging_capacity, backend, sizeof(*backend)) ||
        !esp8266_span_disjoint(config->buffered.rx, config->buffered.rx_capacity,
                                backend, sizeof(*backend)) ||
        !esp8266_span_disjoint(config->buffered.tx, config->buffered.tx_capacity,
                                backend, sizeof(*backend)) ||
        !config->ops.read_byte || !config->ops.tx_ready || !config->ops.write_byte ||
        !config->ops.tx_complete || !config->ops.select_tx_irq || !config->ops.pend) {
        return false;
    }
    if (!esp8266_buffered_port_init(&backend->buffered, &config->buffered)) {
        return false;
    }
    backend->config = *config;
    backend->ticket = 0u;
    backend->length = 0u;
    backend->offset = 0u;
    backend->failed = false;
    backend->port = (esp8266_port_t){
        .context = backend,
        .required = {esp8266_irq_read_rx, esp8266_irq_write_tx, esp8266_irq_now_ms},
        .optional = {.query_tx_idle = esp8266_irq_query_tx_idle,
                     .has_rx_work = esp8266_irq_has_rx_work},
        .capabilities = ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_NOTIFICATION
    };
    return true;
}

/* Consume bad bytes at hardware, but never publish them to the stream. */
static void esp8266_irq_rx(esp8266_irq_port_t *b)
{
    for (size_t i = 0u; i < b->config.rx_budget; ++i) {
        const esp8266_irq_rx_t r = b->config.ops.read_byte(b->config.context);
        if (r.faults) {
            esp8266_buffered_port_fault(&b->buffered, r.faults);
        } else if (r.valid) {
            (void)esp8266_buffered_port_rx_push(&b->buffered, &r.byte, 1u);
        } else {
            return;
        }
    }
    /* Ensure another invocation even for edge-triggered RX sources. */
    b->config.ops.pend(b->config.context);
}

static void esp8266_irq_erase(esp8266_irq_port_t *b)
{
    volatile uint8_t *p = b->config.staging;
    for (size_t i = 0u; i < b->length; ++i) {
        p[i] = 0u;
    }
}

static void esp8266_irq_retire(esp8266_irq_port_t *b)
{
    esp8266_irq_erase(b);
    if (!esp8266_buffered_port_tx_finish(&b->buffered, b->ticket, !b->failed)) {
        esp8266_buffered_port_fault(&b->buffered, ESP8266_IO_ASYNC_ERROR);
    }
    b->ticket = 0u;
    b->length = 0u;
    b->offset = 0u;
    b->failed = false;
}

/* Only ISR service changes interrupt selection or touches the UART transmitter. */
void esp8266_irq_port_service(esp8266_irq_port_t *b)
{
    const esp8266_irq_ops_t *ops = &b->config.ops;
    void *context = b->config.context;
    esp8266_irq_rx(b);
    const esp8266_rx_result_t r = b->buffered.port.required.read_rx(&b->buffered, NULL, 0u);
    if (b->ticket && r.faults) {
        b->failed = true;
    }
    if (b->ticket && (b->failed || b->offset == b->length)) {
        if (b->offset && !ops->tx_complete(context)) {
            ops->select_tx_irq(context, ESP8266_IRQ_TX_COMPLETE);
            return;
        }
        esp8266_irq_retire(b);
    }
    if (!b->ticket && !r.faults) {
        const size_t limit = b->config.staging_capacity < b->config.tx_budget ?
            b->config.staging_capacity : b->config.tx_budget;
        const esp8266_buffered_tx_staging_t staging = {
            .data = b->config.staging, .capacity = limit
        };
        b->length = esp8266_buffered_port_tx_take(&b->buffered, &staging, &b->ticket);
    }
    if (!b->ticket) {
        ops->select_tx_irq(context, ESP8266_IRQ_TX_OFF);
        return;
    }
    for (size_t i = 0u; i < b->config.tx_budget && b->offset < b->length; ++i) {
        if (!ops->tx_ready(context)) {
            break;
        }
        ops->write_byte(context, b->config.staging[b->offset++]);
    }
    /* Never use TXE or a pre-write TC snapshot to retire the batch. */
    ops->select_tx_irq(context, b->offset == b->length ?
        ESP8266_IRQ_TX_COMPLETE : ESP8266_IRQ_TX_READY);
}

void esp8266_irq_port_shutdown(esp8266_irq_port_t *b)
{
    esp8266_irq_erase(b);
    esp8266_buffered_port_tx_shutdown(&b->buffered);
    b->ticket = 0u;
    b->length = 0u;
    b->offset = 0u;
    b->failed = false;
}

bool esp8266_irq_port_rearm(esp8266_irq_port_t *b)
{
    if (b->ticket || !esp8266_buffered_port_rearm(&b->buffered)) {
        return false;
    }
    volatile uint8_t *p = b->config.staging;
    for (size_t i = 0u; i < b->config.staging_capacity; ++i) {
        p[i] = 0u;
    }
    b->length = 0u;
    b->offset = 0u;
    b->failed = false;
    return true;
}
