/**
 * @file esp8266_recovery_port.c
 * @brief Physical recovery interlocks without MCU or board dependencies.
 */
#include "esp8266_recovery_port.h"

static esp8266_rx_result_t esp8266_recovery_port_read_rx(
    void *context, uint8_t *destination, size_t capacity)
{
    const esp8266_recovery_port_t *b = context;
    const esp8266_port_t *uart = b->config.uart;
    if (b->state != ESP8266_RECOVERY_PORT_ONLINE) {
        /* Preserve pending fault evidence without consuming boot traffic. */
        esp8266_rx_result_t r = uart->required.read_rx(uart->context, NULL, 0u);
        r.status = ESP8266_IO_ERROR;
        return r;
    }
    return uart->required.read_rx(uart->context, destination, capacity);
}

static esp8266_tx_result_t esp8266_recovery_port_write_tx(
    void *context, const uint8_t *source, size_t length)
{
    const esp8266_recovery_port_t *b = context;
    const esp8266_port_t *uart = b->config.uart;
    if (b->state != ESP8266_RECOVERY_PORT_ONLINE) {
        return (esp8266_tx_result_t){.status = ESP8266_IO_ERROR};
    }
    return uart->required.write_tx(uart->context, source, length);
}

static uint32_t esp8266_recovery_port_now_ms(void *context)
{
    const esp8266_recovery_port_t *b = context;
    return b->config.uart->required.now_ms(b->config.uart->context);
}

static esp8266_io_status_t esp8266_recovery_port_idle(void *context)
{
    const esp8266_recovery_port_t *b = context;
    return b->config.uart->optional.query_tx_idle(b->config.uart->context);
}

static bool esp8266_recovery_port_has_rx_work(void *context)
{
    const esp8266_recovery_port_t *b = context;
    return b->config.uart->optional.has_rx_work(b->config.uart->context);
}

static esp8266_io_status_t esp8266_recovery_port_abort(void *context)
{
    esp8266_recovery_port_t *b = context;
    if (b->state == ESP8266_RECOVERY_PORT_ABORTING) {
        return ESP8266_IO_OK;
    }
    if (b->state == ESP8266_RECOVERY_PORT_INACTIVE ||
        b->state == ESP8266_RECOVERY_PORT_RETIRED) {
        return ESP8266_IO_ERROR;
    }
    /* Even an unaccepted abort closes normal traffic for this recovery. */
    b->state = ESP8266_RECOVERY_PORT_QUIESCING;
    const esp8266_io_status_t s = b->config.ops.request_abort(b->config.context);
    if (s == ESP8266_IO_OK) {
        b->state = ESP8266_RECOVERY_PORT_ABORTING;
    } else if (s != ESP8266_IO_BUSY) {
        b->state = ESP8266_RECOVERY_PORT_FAILED;
        return ESP8266_IO_ERROR;
    }
    return s;
}

/* Assert only after physical TX retirement; release only after RX retirement. */
static esp8266_io_status_t esp8266_recovery_port_control(
    esp8266_recovery_port_t *b, bool inactive)
{
    if (inactive && (b->state == ESP8266_RECOVERY_PORT_INACTIVE ||
                     b->state == ESP8266_RECOVERY_PORT_RETIRED)) {
        return ESP8266_IO_OK;
    }
    if (!inactive && (b->state == ESP8266_RECOVERY_PORT_BOOT ||
                      b->state == ESP8266_RECOVERY_PORT_BOOT_PROVEN ||
                      b->state == ESP8266_RECOVERY_PORT_ONLINE)) {
        return ESP8266_IO_OK;
    }
    if (!inactive && b->state != ESP8266_RECOVERY_PORT_RETIRED) {
        return ESP8266_IO_ERROR;
    }
    if (inactive && b->state != ESP8266_RECOVERY_PORT_ABORTING) {
        b->state = ESP8266_RECOVERY_PORT_QUIESCING;
    }
    const esp8266_io_status_t idle = esp8266_recovery_port_idle(b);
    if (idle == ESP8266_IO_BUSY) {
        return ESP8266_IO_BUSY;
    }
    if (idle != ESP8266_IO_OK) {
        b->state = ESP8266_RECOVERY_PORT_FAILED;
        return ESP8266_IO_ERROR;
    }
    const esp8266_io_status_t s = b->config.ops.set_inactive(b->config.context, inactive);
    if (s == ESP8266_IO_OK) {
        b->state = inactive ? ESP8266_RECOVERY_PORT_INACTIVE : ESP8266_RECOVERY_PORT_BOOT;
    } else if (s != ESP8266_IO_BUSY) {
        b->state = ESP8266_RECOVERY_PORT_FAILED;
        return ESP8266_IO_ERROR;
    }
    return s;
}

static esp8266_io_status_t esp8266_recovery_port_reset(void *context, bool asserted)
{
    return esp8266_recovery_port_control(context, asserted);
}

static esp8266_io_status_t esp8266_recovery_port_enable(void *context, bool enabled)
{
    return esp8266_recovery_port_control(context, !enabled);
}

static esp8266_io_status_t esp8266_recovery_port_power(void *context, bool powered)
{
    return esp8266_recovery_port_control(context, !powered);
}

static esp8266_io_status_t esp8266_recovery_port_retire_rx(void *context)
{
    esp8266_recovery_port_t *b = context;
    if (b->state == ESP8266_RECOVERY_PORT_RETIRED) {
        return ESP8266_IO_OK;
    }
    if (b->state != ESP8266_RECOVERY_PORT_INACTIVE) {
        return ESP8266_IO_ERROR;
    }
    const esp8266_io_status_t s = b->config.ops.retire_rx(b->config.context);
    if (s == ESP8266_IO_OK) {
        b->state = ESP8266_RECOVERY_PORT_RETIRED;
    } else if (s != ESP8266_IO_BUSY) {
        b->state = ESP8266_RECOVERY_PORT_FAILED;
        return ESP8266_IO_ERROR;
    }
    return s;
}

/* Non-consuming observation; BUSY must contain no bytes or fault bits. */
static esp8266_io_status_t esp8266_recovery_port_rx_status(
    const esp8266_recovery_port_t *b)
{
    const esp8266_port_t *uart = b->config.uart;
    const esp8266_rx_result_t r = uart->required.read_rx(uart->context, NULL, 0u);
    if (r.count || r.faults ||
        (r.status != ESP8266_IO_OK && r.status != ESP8266_IO_BUSY)) {
        return ESP8266_IO_ERROR;
    }
    return r.status;
}

static esp8266_io_status_t esp8266_recovery_port_qualify_boot(void *context)
{
    esp8266_recovery_port_t *b = context;
    if (b->state != ESP8266_RECOVERY_PORT_BOOT &&
        b->state != ESP8266_RECOVERY_PORT_BOOT_PROVEN) {
        return ESP8266_IO_ERROR;
    }
    esp8266_io_status_t s = esp8266_recovery_port_rx_status(b);
    if (s == ESP8266_IO_BUSY) {
        return s;
    }
    if (s != ESP8266_IO_OK) {
        goto failed;
    }
    if (b->state == ESP8266_RECOVERY_PORT_BOOT) {
        s = b->config.ops.qualify_boot(b->config.context);
        if (s == ESP8266_IO_BUSY) {
            return s;
        }
        if (s != ESP8266_IO_OK) {
            goto failed;
        }
        /* The hook may have consumed boot-only bytes. Never replay it. */
        b->state = ESP8266_RECOVERY_PORT_BOOT_PROVEN;
        s = esp8266_recovery_port_rx_status(b);
        if (s == ESP8266_IO_BUSY) {
            return s;
        }
        if (s != ESP8266_IO_OK) {
            goto failed;
        }
    }
    s = esp8266_recovery_port_idle(b);
    if (s == ESP8266_IO_BUSY) {
        return s;
    }
    if (s != ESP8266_IO_OK) {
        goto failed;
    }
    b->state = ESP8266_RECOVERY_PORT_ONLINE;
    return ESP8266_IO_OK;

failed:
    b->state = ESP8266_RECOVERY_PORT_FAILED;
    return ESP8266_IO_ERROR;
}

static bool esp8266_recovery_port_interval(uint32_t value)
{
    return value != 0u && value <= ESP8266_INTERVAL_MAX;
}

bool esp8266_recovery_port_init(
    esp8266_recovery_port_t *backend, const esp8266_recovery_port_config_t *config)
{
    if (!backend || !config || !config->uart || config->uart == &backend->port ||
        !config->ops.set_inactive || !config->ops.retire_rx || !config->ops.qualify_boot) {
        return false;
    }
    const esp8266_port_t *uart = config->uart;
    if (!uart->required.read_rx || !uart->required.write_tx || !uart->required.now_ms ||
        !(uart->capabilities & ESP8266_HW_TX_QUIESCENCE) || !uart->optional.query_tx_idle ||
        ((uart->capabilities & ESP8266_HW_RX_NOTIFICATION) && !uart->optional.has_rx_work) ||
        config->timing.reset_hold_ms > ESP8266_INTERVAL_MAX ||
        config->timing.enable_hold_ms > ESP8266_INTERVAL_MAX ||
        config->timing.power_off_ms > ESP8266_INTERVAL_MAX ||
        config->timing.power_settle_ms > ESP8266_INTERVAL_MAX) {
        return false;
    }
    esp8266_port_t port = {
        .context = backend,
        .required = {esp8266_recovery_port_read_rx, esp8266_recovery_port_write_tx,
                     esp8266_recovery_port_now_ms},
        .optional = {.query_tx_idle = esp8266_recovery_port_idle,
                     .retire_rx = esp8266_recovery_port_retire_rx,
                     .qualify_boot = esp8266_recovery_port_qualify_boot},
        .timing = config->timing,
        .capabilities = ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_RETIREMENT |
            ESP8266_HW_BOOT_QUALIFICATION
    };
    switch (config->actuator) {
    case ESP8266_RECOVERY_PORT_RESET:
        if (!esp8266_recovery_port_interval(config->timing.reset_hold_ms)) {
            return false;
        }
        port.capabilities |= ESP8266_HW_RESET;
        port.optional.set_reset_asserted = esp8266_recovery_port_reset;
        break;
    case ESP8266_RECOVERY_PORT_ENABLE:
        if (!esp8266_recovery_port_interval(config->timing.enable_hold_ms)) {
            return false;
        }
        port.capabilities |= ESP8266_HW_ENABLE;
        port.optional.set_enabled = esp8266_recovery_port_enable;
        break;
    case ESP8266_RECOVERY_PORT_POWER:
        if (!esp8266_recovery_port_interval(config->timing.power_off_ms) ||
            !esp8266_recovery_port_interval(config->timing.power_settle_ms)) {
            return false;
        }
        port.capabilities |= ESP8266_HW_POWER;
        port.optional.set_powered = esp8266_recovery_port_power;
        break;
    default:
        return false;
    }
    if (config->ops.request_abort) {
        port.capabilities |= ESP8266_HW_ABORT;
        port.optional.request_abort = esp8266_recovery_port_abort;
    }
    if (uart->capabilities & ESP8266_HW_RX_NOTIFICATION) {
        port.capabilities |= ESP8266_HW_RX_NOTIFICATION;
        port.optional.has_rx_work = esp8266_recovery_port_has_rx_work;
    }
    if (uart->capabilities & ESP8266_HW_FLOW) {
        if (!uart->flow_available || (uart->flow_available & ~ESP8266_FLOW_RTS_CTS)) {
            return false;
        }
        port.capabilities |= ESP8266_HW_FLOW;
        port.flow_available = uart->flow_available;
    }
    *backend = (esp8266_recovery_port_t){.port = port, .config = *config};
    return true;
}
