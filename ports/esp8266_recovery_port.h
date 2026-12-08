/**
 * @file esp8266_recovery_port.h
 * @brief Optional physical recovery boundary over a caller-owned UART port.
 */
#ifndef ESP8266_RECOVERY_PORT_H
#define ESP8266_RECOVERY_PORT_H

#include "esp8266_port.h"

/** @brief One board-qualified physical actuator per descriptor. */
typedef enum {
    ESP8266_RECOVERY_PORT_RESET = 0,
    ESP8266_RECOVERY_PORT_ENABLE,
    ESP8266_RECOVERY_PORT_POWER
} esp8266_recovery_port_actuator_t;

/** @brief Physical boundary state; normal UART acceptance only when ONLINE. */
typedef enum {
    ESP8266_RECOVERY_PORT_UNQUALIFIED = 0,
    ESP8266_RECOVERY_PORT_ONLINE,
    ESP8266_RECOVERY_PORT_ABORTING,
    ESP8266_RECOVERY_PORT_INACTIVE,
    ESP8266_RECOVERY_PORT_RETIRED,
    ESP8266_RECOVERY_PORT_BOOT,
    ESP8266_RECOVERY_PORT_FAILED,
    ESP8266_RECOVERY_PORT_QUIESCING, /**< Recovery requested; normal traffic gated. */
    ESP8266_RECOVERY_PORT_BOOT_PROVEN /**< Boot hook succeeded; final observation pending. */
} esp8266_recovery_port_state_t;

/** @brief Board-owned, bounded physical operations.
 * @details set_inactive(true) proves the selected actuator holds the module
 *     inactive, including electrical interlocks. false releases only into
 *     normal flash boot (not download mode). BUSY accepts no new transition.
 *     retire_rx runs while inactive; on OK old UART/DMA/ISR/FIFO/queue bytes
 *     and faults are retired, nested UART is rearmed and a fresh boot epoch
 *     is armed. Never discard bytes/faults from the new epoch after OK.
 *     qualify_boot uses that epoch and proves normal AT command mode and
 *     command boundary, not just ready or elapsed delay. May read nested UART
 *     directly to consume attributable boot traffic, preserving later data.
 *     request_abort optionally requests asynchronous stop; on OK no new TX
 *     may start and platform must retire/discard old TX after physical proof.
 *     Nested query_tx_idle remains the authority for physical retirement.
 *     All hooks run in serialized owner context, never call driver core or
 *     reenter this decorator. After a recovery request, BUSY never reopens
 *     normal UART traffic. Boot hook OK is single-use per epoch; the wrapper
 *     may poll final status/idle without repeating the hook.
 */
typedef struct {
    esp8266_port_set_control_t set_inactive;
    esp8266_port_retire_rx_t retire_rx;
    esp8266_port_qualify_boot_t qualify_boot;
    esp8266_port_request_abort_t request_abort;
} esp8266_recovery_port_ops_t;

/** @brief Configuration copied at init; nested descriptor remains immutable.
 * @details Exclusive nested UART ownership. Platform may reset nested runtime
 *     queues/counters during retire_rx only while all producers are stopped,
 *     without changing the live descriptor. Core provides hold/settle guards;
 *     board hooks independently enforce actual electrical timing.
 */
typedef struct {
    const esp8266_port_t *uart;
    void *context;
    esp8266_recovery_port_ops_t ops;
    esp8266_recovery_port_actuator_t actuator;
    esp8266_port_timing_t timing;
} esp8266_recovery_port_config_t;

/** @brief Live physical port; bind only outer descriptor, never copy or move. */
typedef struct {
    esp8266_port_t port;
    esp8266_recovery_port_config_t config;
    esp8266_recovery_port_state_t state;
} esp8266_recovery_port_t;

/** @brief Build a controlled-reset-only descriptor; no hardware calls.
 * @details Requires nested TX quiescence. Normal TX/RX remain blocked until
 *     physical inactivation, retirement, release and boot qualification.
 *     Does not advertise software reset, bootloader or UART reconfiguration.
 *     Returns false on invalid configuration; output unchanged.
 */
bool esp8266_recovery_port_init(
    esp8266_recovery_port_t *backend, const esp8266_recovery_port_config_t *config);

#endif /* ESP8266_RECOVERY_PORT_H */
