/**
 * @file esp8266_dma_port.h
 * @brief Optional UART DMA adapter over the buffered port.
 */
#ifndef ESP8266_DMA_PORT_H
#define ESP8266_DMA_PORT_H

#include "esp8266_buffered_port.h"

/** @brief Coherent cumulative RX observation in the current DMA epoch.
 * @details committed counts consecutive CPU-visible completed bytes since
 *     DMA start. frontier is an upper bound on bytes whose writes have
 *     started (including in-flight writes). Both count from zero, never wrap.
 *     The platform must report LOSS if the count or epoch is ambiguous.
 */
typedef struct {
    uint64_t committed;
    uint64_t frontier;
    uint32_t faults;
} esp8266_dma_rx_snapshot_t;

/** @brief Hardware hooks; only pend is callable outside serialized service.
 * @details rx_snapshot orders CPU reads against DMA progress and exposes
 *     coherent RX memory; before-copy and after-copy snapshots must bound
 *     every potentially overwriting DMA write during that copy. Use dedicated
 *     noncacheable RX memory or a proven equivalent cache protocol.
 *     start_tx OK accepts the entire batch, BUSY accepts nothing and retains
 *     no pointer, ERROR may leave hardware ownership uncertain. On OK/ERROR
 *     staging is retained until tx_idle proves retirement. start_tx owns
 *     cache clean and stale TC invalidation before enabling DMA.
 *     poll_tx OK proves successful DMA completion, BUSY means pending,
 *     ERROR latches an asynchronous fault. tx_idle proves that DMA, UART
 *     FIFO and shifter cannot emit old bytes; it is not DMA TC alone.
 *     pend requests non-inline serialized service without lost wakeups.
 *     All hooks are bounded and nonblocking.
 */
typedef struct {
    esp8266_dma_rx_snapshot_t (*rx_snapshot)(void *context);
    esp8266_io_status_t (*start_tx)(void *context, const uint8_t *source, size_t length);
    esp8266_io_status_t (*poll_tx)(void *context);
    bool (*tx_idle)(void *context);
    void (*pend)(void *context);
} esp8266_dma_ops_t;

/** @brief Caller-owned disjoint buffers and platform hooks.
 * @details Single-core serialized owner and non-reentrant service; the owner
 *     cannot execute while service runs. DMA itself may advance during service.
 *     The DMA ring starts at byte zero, byte transfers only. RX scratch is CPU
 *     owned; TX staging is hardware-owned after start until physical retirement.
 */
typedef struct {
    esp8266_buffered_port_config_t buffered;
    void *context;
    esp8266_dma_ops_t ops;
    const volatile uint8_t *rx_ring;
    size_t rx_ring_capacity;
    uint8_t *rx_scratch;
    size_t rx_scratch_capacity;
    uint8_t *tx_staging;
    size_t tx_staging_capacity;
    size_t rx_budget;
    size_t tx_budget;
} esp8266_dma_port_config_t;

/** @brief Live adapter; do not move or mutate while bound. */
typedef struct {
    esp8266_port_t port;
    esp8266_buffered_port_t buffered;
    esp8266_dma_port_config_t config;
    uint64_t consumed;
    uint64_t observed;
    uint32_t ticket;
    size_t tx_length;
    bool started;
    bool dma_done;
    bool failed;
} esp8266_dma_port_t;

/** @brief Initialize before enabling DMA, with zero RX epoch and idle TX.
 * @pre Core unbound, service stopped, all storage disjoint.
 * @details Bind only outer port. Init does not configure hardware.
 */
bool esp8266_dma_port_init(
    esp8266_dma_port_t *backend, const esp8266_dma_port_config_t *config);

/** @brief Bounded RX copy/validation and one TX batch service.
 * @details Invoke from serialized HT/TC/IDLE/error/deferred service.
 *     Platform must also provide periodic service for BUSY and missed hints.
 *     On RX fault no new TX starts; already active DMA may finish its batch.
 *     No implicit hardware abort, restart or epoch rebase.
 */
void esp8266_dma_port_service(esp8266_dma_port_t *backend);

/** @brief External destructive teardown after proven physical retirement.
 * @pre Core paused, DMA and service stopped, old bytes cannot reach UART.
 *     Does not stop hardware itself. Caller separately retires DMA RX memory.
 */
void esp8266_dma_port_shutdown(esp8266_dma_port_t *backend);

/** @brief Rearm queues and zero-based RX epoch without rebinding the port.
 * @pre Same as buffered_port_rearm; DMA stopped, stale completions retired,
 *     platform producer counters reset, next RX DMA begins at ring index zero.
 *     Call shutdown first if TX was outstanding. No hardware start is performed.
 */
bool esp8266_dma_port_rearm(esp8266_dma_port_t *backend);

#endif /* ESP8266_DMA_PORT_H */
