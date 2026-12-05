#ifndef MOCK_PORT_H
#define MOCK_PORT_H
#include "esp8266.h"

typedef struct {
    uint32_t now;
    uint32_t calls;
    esp8266_rx_result_t rx;
} mock_t;
static inline esp8266_rx_result_t mock_read(void *ctx, uint8_t *dst, size_t cap)
{
    mock_t *m = ctx;
    (void)dst; (void)cap;
    ++m->calls;
    const esp8266_rx_result_t r = m->rx;
    m->rx = (esp8266_rx_result_t){0};
    return r;
}
static inline esp8266_tx_result_t mock_write(void *ctx, const uint8_t *src, size_t len)
{
    mock_t *m = ctx;
    (void)src;
    ++m->calls;
    return (esp8266_tx_result_t){len, ESP8266_IO_OK};
}
static inline uint32_t mock_clock(void *ctx) { return ((mock_t *)ctx)->now; }
static inline esp8266_io_status_t mock_control(void *ctx, bool value)
{
    (void)value; ++((mock_t *)ctx)->calls; return ESP8266_IO_OK;
}
static inline esp8266_io_status_t mock_reconfigure(void *ctx, const esp8266_uart_config_t *cfg)
{
    (void)cfg; ++((mock_t *)ctx)->calls; return ESP8266_IO_OK;
}
static inline esp8266_io_status_t mock_operation(void *ctx)
{
    ++((mock_t *)ctx)->calls; return ESP8266_IO_OK;
}
static inline bool mock_hint(void *ctx) { return ((mock_t *)ctx)->rx.faults != 0u; }
static inline esp8266_port_t mock_port(mock_t *m)
{
    return (esp8266_port_t){ .context = m,
        .required = {mock_read, mock_write, mock_clock},
        .optional = {mock_control, mock_control, mock_control, mock_control,
                     mock_reconfigure, mock_operation, mock_operation, mock_hint} };
}
#endif
