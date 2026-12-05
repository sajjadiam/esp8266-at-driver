#include "esp8266.h"
#include "esp8266_time.h"

static bool port_valid(const esp8266_port_t *p)
{
    const uint32_t h = p->capabilities;
    return (h & (uint32_t)~ESP8266_HW_ALL) == 0u &&
        p->required.read_rx && p->required.write_tx && p->required.now_ms &&
        (!(h & ESP8266_HW_ENABLE) || p->optional.set_enabled) &&
        (!(h & ESP8266_HW_RESET) || p->optional.set_reset_asserted) &&
        (!(h & ESP8266_HW_POWER) || p->optional.set_powered) &&
        (!(h & ESP8266_HW_BOOT) || p->optional.set_bootloader) &&
        (!(h & ESP8266_HW_RECONFIGURE) || p->optional.configure_uart) &&
        (!(h & ESP8266_HW_ABORT) || p->optional.request_abort) &&
        (!(h & ESP8266_HW_TX_QUIESCENCE) || p->optional.query_tx_idle) &&
        (!(h & ESP8266_HW_RX_NOTIFICATION) || p->optional.has_rx_work);
}

static bool config_valid(const esp8266_config_t *c, uint32_t h)
{
    const esp8266_uart_config_t *u = &c->uart;
    return u->baud_rate != 0u && (u->data_bits == 7u || u->data_bits == 8u) &&
        (u->stop_bits == ESP8266_STOP_1 || u->stop_bits == ESP8266_STOP_1_5 ||
         u->stop_bits == ESP8266_STOP_2) &&
        (u->parity == ESP8266_PARITY_NONE || u->parity == ESP8266_PARITY_ODD ||
         u->parity == ESP8266_PARITY_EVEN) &&
        (u->flow & (uint32_t)~(ESP8266_FLOW_RTS | ESP8266_FLOW_CTS)) == 0u &&
        (u->flow == 0u || (h & ESP8266_HW_FLOW) != 0u) &&
        (c->profile == ESP8266_PROFILE_AUTO || c->profile == ESP8266_PROFILE_ESP_AT_2_3) &&
        (c->features & (uint32_t)~ESP8266_SW_COMPILED) == 0u &&
        esp8266_interval_valid(c->command_timeout_ms) &&
        c->line_buffer && c->line_capacity > 0u && c->command_buffer &&
        c->command_capacity >= 4u && c->line_buffer != c->command_buffer;
}

esp8266_status_t esp8266_init(esp8266_t *dev, const esp8266_config_t *cfg,
                              const esp8266_port_t *port)
{
    if (!dev || !cfg || !port) return ESP8266_INVALID_ARGUMENT;
    if (dev->snapshot.state != ESP8266_UNINITIALIZED) return ESP8266_INVALID_STATE;
    if (!port_valid(port) || !config_valid(cfg, port->capabilities))
        return ESP8266_INVALID_CONFIGURATION;
    *dev = (esp8266_t){ .port = port, .config = *cfg,
        .snapshot = { .state = ESP8266_UNSYNCHRONIZED,
            .hardware_capabilities = port->capabilities,
            .software_features = cfg->features } };
    return ESP8266_OK;
}

esp8266_status_t esp8266_process(esp8266_t *dev, const esp8266_budget_t *budget,
                                 esp8266_work_t *work)
{
    if (!dev || !budget || !work || budget->max_transitions == 0u)
        return ESP8266_INVALID_ARGUMENT;
    if (dev->snapshot.state == ESP8266_UNINITIALIZED) return ESP8266_INVALID_STATE;
    *work = (esp8266_work_t){0};
    if (dev->snapshot.state == ESP8266_STATE_FAULT) return ESP8266_FAULT;
    const esp8266_rx_result_t r = dev->port->required.read_rx(dev->port->context, NULL, 0u);
    if (r.count == 0u && r.faults == 0u &&
        (r.status == ESP8266_IO_OK || r.status == ESP8266_IO_BUSY)) return ESP8266_OK;
    dev->snapshot.uart_faults = r.faults;
    dev->snapshot.last_error = (r.count == 0u && r.status == ESP8266_IO_OK &&
        (r.faults & ESP8266_RX_OVERRUN) != 0u &&
        (r.faults & (uint32_t)~(ESP8266_RX_LOSS | ESP8266_RX_OVERRUN)) == 0u)
        ? ESP8266_BUFFER_OVERFLOW : ESP8266_UART_ERROR;
    dev->snapshot.state = ESP8266_STATE_FAULT;
#if ESP8266_ENABLE_DIAGNOSTICS
    if ((dev->snapshot.software_features & ESP8266_SW_DIAGNOSTICS) != 0u &&
        dev->snapshot.uart_fault_count != UINT32_MAX) ++dev->snapshot.uart_fault_count;
#endif
    work->transitions = 1u;
    return dev->snapshot.last_error;
}

esp8266_status_t esp8266_get_state(const esp8266_t *dev, esp8266_snapshot_t *state)
{
    if (!dev || !state) return ESP8266_INVALID_ARGUMENT;
    if (dev->snapshot.state == ESP8266_UNINITIALIZED) return ESP8266_INVALID_STATE;
    *state = dev->snapshot;
    return ESP8266_OK;
}

esp8266_status_t esp8266_deinit(esp8266_t *dev)
{
    if (!dev) return ESP8266_INVALID_ARGUMENT;
    if (dev->snapshot.state == ESP8266_UNINITIALIZED) return ESP8266_INVALID_STATE;
    *dev = (esp8266_t){0};
    return ESP8266_OK;
}
