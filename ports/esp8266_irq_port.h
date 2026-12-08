/**
 * @file esp8266_irq_port.h
 * @brief Optional interrupt-driven UART adapter over the buffered port.
 */
#ifndef ESP8266_IRQ_PORT_H
#define ESP8266_IRQ_PORT_H

#include "esp8266_buffered_port.h"

/** @brief Exclusive TX interrupt selection; RX/error IRQs are independent. */
typedef enum {
    ESP8266_IRQ_TX_OFF = 0,
    ESP8266_IRQ_TX_READY,
    ESP8266_IRQ_TX_COMPLETE
} esp8266_irq_tx_mode_t;

/** @brief One hardware RX observation; faults invalidate the associated byte. */
typedef struct {
    uint32_t faults;
    uint8_t byte;
    bool valid;
} esp8266_irq_rx_t;

/** @brief Hardware hooks; all except pend are called exclusively from service.
 * @details RX hook acknowledges hardware flags according to the MCU manual.
 *     Return valid=false and faults=0 only if no RX/error work remains.
 *     tx_ready proves that write_byte accepts exactly one octet. write_byte
 *     must invalidate stale TC evidence. tx_complete proves physical wire idle.
 *     select_tx_irq changes only TX IRQ sources; an already asserted condition
 *     must cause service. pend schedules service even when TX IRQs are off,
 *     never invokes service synchronously, and cannot lose a concurrent pend.
 *     Every hook is bounded, nonblocking and has a valid hardware context.
 */
typedef struct {
    esp8266_irq_rx_t (*read_byte)(void *context);
    bool (*tx_ready)(void *context);
    void (*write_byte)(void *context, uint8_t byte);
    bool (*tx_complete)(void *context);
    void (*select_tx_irq)(void *context, esp8266_irq_tx_mode_t mode);
    void (*pend)(void *context);
} esp8266_irq_ops_t;

/** @brief Caller-backed configuration; no memory retained except named storage.
 * @details Single-core serialized owner and one non-reentrant IRQ service.
 *     Only service produces RX/faults or operates TX hardware. Queue exclusion
 *     must cover the owner and IRQ. Staging is disjoint from all other storage.
 */
typedef struct {
    esp8266_buffered_port_config_t buffered;
    void *context;
    esp8266_irq_ops_t ops;
    uint8_t *staging;
    size_t staging_capacity;
    size_t rx_budget;
    size_t tx_budget;
} esp8266_irq_port_config_t;

/** @brief Live adapter; ISR-owned fields must not be modified by the owner. */
typedef struct {
    esp8266_port_t port;
    esp8266_buffered_port_t buffered;
    esp8266_irq_port_config_t config;
    uint32_t ticket;
    size_t length;
    size_t offset;
    bool failed;
} esp8266_irq_port_t;

/** @brief Initialize while hardware idle, IRQ disabled and core unbound.
 * @details Caller configures UART, enables RX/error IRQs and selects TX_OFF
 *     before enabling service. No hardware callback is invoked by init.
 *     Bind only &backend.port, never the nested buffered descriptor.
 */
bool esp8266_irq_port_init(
    esp8266_irq_port_t *backend, const esp8266_irq_port_config_t *config);

/** @brief Service bounded RX observations and TX bytes in the UART ISR.
 * @pre Exclusive non-reentrant service, valid initialized backend.
 * @details No core calls. RX/error processing precedes TX. One staging claim
 *     per invocation, bounded by tx_budget. A claimed batch remains active
 *     until physical TC; on fault discard unsent staging and wait for TC.
 *     Caller must continue service for pending hardware flags.
 */
void esp8266_irq_port_service(esp8266_irq_port_t *backend);

/** @brief External destructive teardown after hardware is proven retired.
 * @pre Core service paused, IRQ disabled, hardware and producers stopped,
 *     no old bytes can reach wire. Does not stop or reset hardware itself.
 */
void esp8266_irq_port_shutdown(esp8266_irq_port_t *backend);

/** @brief Rearm queues with immutable descriptors after physical retirement.
 * @pre Same as buffered_port_rearm; UART IRQ disabled and stale flags retired.
 *     Call shutdown first if TX was outstanding. Enable fresh RX only after OK.
 */
bool esp8266_irq_port_rearm(esp8266_irq_port_t *backend);

#endif /* ESP8266_IRQ_PORT_H */
