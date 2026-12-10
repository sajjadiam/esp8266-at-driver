/**
 * @file esp8266_buffered_port.h
 * @brief Optional MCU-independent UART queue backend.
 * @details Caller owns buffers, hardware and interrupt/DMA synchronization.
 *     Initialize only while unbound and all producers are stopped.
 */
#ifndef ESP8266_BUFFERED_PORT_H
#define ESP8266_BUFFERED_PORT_H

#include "esp8266_port.h"

/** @brief Interrupt/producer exclusion with saved platform state. */
typedef uintptr_t (*esp8266_buffered_enter_t)(void *context);
typedef void (*esp8266_buffered_leave_t)(void *context, uintptr_t state);

/** @brief Caller-backed byte queue; all indices protected by the same exclusion. */
typedef struct {
    uint8_t *data;
    size_t capacity;
    size_t read;
    size_t write;
    size_t count;
} esp8266_buffered_queue_t;

/** @brief Configuration borrowed only during init; all storage is caller-owned.
 * @details enter/leave must be bounded and safe in every calling context,
 *     exclude all participating producers and provide memory ordering.
 *     now_ms must be coherent and independently race-safe.
 *     Buffers, context and driver workspace must be disjoint.
 */
typedef struct {
    void *context;
    esp8266_buffered_enter_t enter;
    esp8266_buffered_leave_t leave;
    esp8266_port_now_ms_t now_ms;
    uint8_t *rx;
    size_t rx_capacity;
    uint8_t *tx;
    size_t tx_capacity;
} esp8266_buffered_port_config_t;

/** @brief Live backend; do not copy, move or mutate while bound. */
typedef struct {
    esp8266_port_t port;
    esp8266_buffered_port_config_t config;
    esp8266_buffered_queue_t rx;
    esp8266_buffered_queue_t tx;
    uint32_t faults;
    uint32_t next_ticket;
    uint32_t active_ticket;
} esp8266_buffered_port_t;

/** @brief Build a UART-only descriptor with TX quiescence and RX hint.
 * @pre Hardware is idle, old RX retired, no active producers or bound core.
 * @return False on invalid input; output unchanged.
 */
bool esp8266_buffered_port_init(
    esp8266_buffered_port_t *backend,
    const esp8266_buffered_port_config_t *config);

/** @brief Copy RX prefix from an ISR/DMA producer; latch LOSS|OVERRUN on overflow.
 * @details Source is borrowed only for this call. No overwrite of queued bytes.
 *     On sticky fault, no further RX is accepted until external shutdown/reinit.
 */
size_t esp8266_buffered_port_rx_push(
    esp8266_buffered_port_t *backend, const uint8_t *source, size_t length);

/** @brief Latch UART or asynchronous TX fault bits. Never silently clears them. */
void esp8266_buffered_port_fault(esp8266_buffered_port_t *backend, uint32_t faults);

/** @brief Hardware-owned writable TX staging span; descriptor is not retained. */
typedef struct {
    uint8_t *data; /**< Writable staging memory. */
    size_t capacity; /**< Maximum bytes to claim. */
} esp8266_buffered_tx_staging_t;

/** @brief Copy one TX batch to hardware-owned staging and issue a unique ticket.
 * @details At most one outstanding batch. Zero progress leaves ticket unchanged.
 *     Destination must remain owned by the backend hardware until physical
 *     completion. Never start a transfer without a successful claim.
 *     The staging descriptor itself is only read during this call.
 *     A zero capacity or NULL descriptor, data, backend or ticket returns zero.
 * @pre Non-NULL backend is initialized; staging bytes and ticket are disjoint
 *     from queue storage, descriptor and live backend state (except the
 *     caller's external ticket field). Descriptors are stable during this call.
 */
size_t esp8266_buffered_port_tx_take(
    esp8266_buffered_port_t *backend,
    const esp8266_buffered_tx_staging_t *staging,
    uint32_t *ticket
);

/** @brief Retire a matching ticket only after UART and producer are physically idle.
 * @pre Hardware has proven DMA/ISR, FIFO and shift register can emit no batch bytes.
 *     DMA complete alone is not sufficient. success=false latches ASYNC_ERROR.
 * @return False for stale/invalid ticket, with no state change.
 */
bool esp8266_buffered_port_tx_finish(
    esp8266_buffered_port_t *backend, uint32_t ticket, bool success);

/** @brief Destructive external shutdown of TX after proven physical retirement.
 * @pre No concurrent driver service or hardware TX producer; DMA/ISR/FIFO/shifter
 *     proven incapable of transmitting old data. Does not stop hardware itself.
 * @details Discards pending TX, latches ASYNC_ERROR, prevents further acceptance.
 *     Allows quiescence observation for teardown; not an AT recovery operation.
 */
void esp8266_buffered_port_tx_shutdown(esp8266_buffered_port_t *backend);

/** @brief Retire old queue contents and faults without changing the descriptor.
 * @pre Core paused at physical RX retirement; module inactive, all producers
 *     stopped, UART/DMA/FIFO retired, no old callback can subsequently execute.
 *     Call only with exclusive ownership and before arming fresh reception.
 * @details Reject outstanding TX or exhausted tickets without changing state.
 *     Preserve ticket sequence; clear old queue storage and sticky faults.
 */
bool esp8266_buffered_port_rearm(esp8266_buffered_port_t *backend);

#endif /* ESP8266_BUFFERED_PORT_H */
