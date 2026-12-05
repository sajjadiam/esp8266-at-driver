#ifndef ESP8266_PORT_H
#define ESP8266_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* All callbacks: serialized owner context, bounded, non-blocking. */
typedef enum { ESP8266_IO_OK, ESP8266_IO_BUSY, ESP8266_IO_ERROR } esp8266_io_status_t;
typedef enum { ESP8266_PARITY_NONE, ESP8266_PARITY_ODD, ESP8266_PARITY_EVEN } esp8266_parity_t;
typedef enum { ESP8266_STOP_1, ESP8266_STOP_1_5, ESP8266_STOP_2 } esp8266_stop_t;
#define ESP8266_FLOW_RTS UINT32_C(1)
#define ESP8266_FLOW_CTS UINT32_C(2)
typedef struct {
    uint32_t baud_rate;
    uint8_t data_bits;
    esp8266_stop_t stop_bits;
    esp8266_parity_t parity;
    uint32_t flow; /* Host-side RTS/CTS configuration. */
} esp8266_uart_config_t;

#define ESP8266_HW_ENABLE          (UINT32_C(1) << 0)
#define ESP8266_HW_RESET           (UINT32_C(1) << 1)
#define ESP8266_HW_POWER           (UINT32_C(1) << 2)
#define ESP8266_HW_BOOT            (UINT32_C(1) << 3)
#define ESP8266_HW_FLOW            (UINT32_C(1) << 4)
#define ESP8266_HW_RECONFIGURE     (UINT32_C(1) << 5)
#define ESP8266_HW_ABORT           (UINT32_C(1) << 6)
#define ESP8266_HW_TX_QUIESCENCE   (UINT32_C(1) << 7)
#define ESP8266_HW_RX_NOTIFICATION (UINT32_C(1) << 8)
#define ESP8266_HW_ALL UINT32_C(0x1ff)
#define ESP8266_RX_LOSS    (UINT32_C(1) << 0)
#define ESP8266_RX_OVERRUN (UINT32_C(1) << 1)
#define ESP8266_RX_FRAMING (UINT32_C(1) << 2)
#define ESP8266_RX_NOISE   (UINT32_C(1) << 3)
#define ESP8266_IO_ASYNC_ERROR (UINT32_C(1) << 4)

typedef struct {
    size_t count;
    uint32_t faults;
    esp8266_io_status_t status;
} esp8266_rx_result_t;
typedef struct {
    size_t accepted;
    esp8266_io_status_t status;
} esp8266_tx_result_t;

typedef struct {
    /* cap=0/dst=NULL: consume sticky faults only, never RX bytes. */
    esp8266_rx_result_t (*read_rx)(void *ctx, uint8_t *dst, size_t cap);
    /* Accepted prefix copied/consumed before return, even on error. */
    esp8266_tx_result_t (*write_tx)(void *ctx, const uint8_t *src, size_t len);
    /* Monotonic modulo-2^32 milliseconds; no reset while bound. */
    uint32_t (*now_ms)(void *ctx);
} esp8266_required_ops_t;

typedef struct {
    esp8266_io_status_t (*set_enabled)(void *ctx, bool enabled);
    esp8266_io_status_t (*set_reset_asserted)(void *ctx, bool asserted);
    esp8266_io_status_t (*set_powered)(void *ctx, bool powered);
    esp8266_io_status_t (*set_bootloader)(void *ctx, bool bootloader);
    esp8266_io_status_t (*configure_uart)(void *ctx, const esp8266_uart_config_t *cfg);
    esp8266_io_status_t (*request_abort)(void *ctx);
    /* OK: idle, BUSY: not idle, ERROR: unknown. Includes wire and queued TX. */
    esp8266_io_status_t (*query_tx_idle)(void *ctx);
    bool (*has_rx_work)(void *ctx);
} esp8266_optional_ops_t;

typedef struct {
    void *context;
    uint32_t capabilities;
    esp8266_required_ops_t required;
    esp8266_optional_ops_t optional;
} esp8266_port_t;
#endif
