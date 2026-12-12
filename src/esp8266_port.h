/**
 * @file esp8266_port.h
 * @brief Application-owned hardware interface for the ESP8266 AT driver.
 *
 * @details Design-review draft. All callbacks are bounded and non-blocking, invoked in the
 *     serialized owner context. The backend owns UART, interrupt/DMA synchronization, GPIO,
 *     electrical interlocks and board-specific timing. No vendor types or heap are required.
 * @note Port descriptors are immutable while bound; context and backend storage remain valid
 *     until successful deinit. A NULL context is permitted if the callbacks support it.
 * @warning The application must grant exclusive ownership of the AT byte stream. An ISR or DMA
 *     may operate the backend, but must not call the portable driver or retain its byte pointers.
 * @see esp8266.h, esp8266_config.h
 */
#ifndef ESP8266_PORT_H
#define ESP8266_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp8266_config.h"

/** @brief Result of one bounded backend operation; not an AT transaction result. */
typedef enum {
    ESP8266_IO_OK = 0, /**< Completed operation or accepted prefix, as documented. */
    ESP8266_IO_BUSY, /**< No newly requested work accepted; retry later. */
    ESP8266_IO_ERROR /**< Backend failure; hardware or wire state may be uncertain. */
} esp8266_io_status_t;

/** @brief Host UART parity; values are not AT wire encodings. */
typedef enum {
    ESP8266_PARITY_NONE = 0, /**< No parity. */
    ESP8266_PARITY_ODD, /**< Odd parity. */
    ESP8266_PARITY_EVEN /**< Even parity. */
} esp8266_parity_t;

/** @brief Host UART stop-bit selection; values are not AT wire encodings. */
typedef enum {
    ESP8266_STOP_1 = 0, /**< One stop bit. */
    ESP8266_STOP_1_5, /**< One and a half stop bits, if supported. */
    ESP8266_STOP_2 /**< Two stop bits. */
} esp8266_stop_t;

/** @brief No hardware flow control. */
#define ESP8266_FLOW_NONE UINT32_C(0)
/** @brief Host RTS output controls module transmission. */
#define ESP8266_FLOW_RTS (UINT32_C(1) << 0)
/** @brief Host CTS input controls host transmission. */
#define ESP8266_FLOW_CTS (UINT32_C(1) << 1)
/** @brief Both host flow-control signals. */
#define ESP8266_FLOW_RTS_CTS (ESP8266_FLOW_RTS | ESP8266_FLOW_CTS)

/** @brief Requested host UART configuration, not measured hardware state. */
typedef struct {
    uint32_t baud_rate; /**< Baud, nonzero and supported by host and module. */
    uint32_t flow; /**< Bitwise ESP8266_FLOW_* flags, from host perspective. */
    esp8266_stop_t stop_bits; /**< Requested stop bits. */
    esp8266_parity_t parity; /**< Requested parity. */
    uint8_t data_bits; /**< Host data bits; AT text needs at least 7, binary requires 8. */
} esp8266_uart_config_t;

/* Physical board capabilities; values remain stable across build configurations. */
/** @brief Logical chip-enable control. */
#define ESP8266_HW_ENABLE (UINT32_C(1) << 0)
/** @brief Logical reset assertion control. */
#define ESP8266_HW_RESET (UINT32_C(1) << 1)
/** @brief Actual power-rail switching, not chip enable. */
#define ESP8266_HW_POWER (UINT32_C(1) << 2)
/** @brief Board-qualified boot-strap control. */
#define ESP8266_HW_BOOT (UINT32_C(1) << 3)
/** @brief At least one wired and usable host flow-control direction. */
#define ESP8266_HW_FLOW (UINT32_C(1) << 4)
/** @brief Coordinated host UART reconfiguration. */
#define ESP8266_HW_RECONFIGURE (UINT32_C(1) << 5)
/** @brief Request cancellation of pending backend TX. */
#define ESP8266_HW_ABORT (UINT32_C(1) << 6)
/** @brief Query physical and queued TX quiescence. */
#define ESP8266_HW_TX_QUIESCENCE (UINT32_C(1) << 7)
/** @brief Conservative immediate RX service hint. */
#define ESP8266_HW_RX_NOTIFICATION (UINT32_C(1) << 8)
/** @brief Retire stale RX while selected physical control holds the module inactive. */
#define ESP8266_HW_RX_RETIREMENT (UINT32_C(1) << 9)
/** @brief Qualify the current physical boot and normal command boundary. */
#define ESP8266_HW_BOOT_QUALIFICATION (UINT32_C(1) << 10)
/** @brief Arm a fresh software-reset boot observation epoch. */
#define ESP8266_HW_SOFTWARE_RESET_EPOCH (UINT32_C(1) << 11)
/** @brief All defined hardware bits, including build-disabled operations. */
#define ESP8266_HW_ALL UINT32_C(0xfff)

/* Sticky fault bits, reported atomically with the observed RX result. */
/** @brief RX byte loss or unknown stream gap. */
#define ESP8266_RX_LOSS (UINT32_C(1) << 0)
/** @brief Hardware or software receive overrun. */
#define ESP8266_RX_OVERRUN (UINT32_C(1) << 1)
/** @brief UART framing error. */
#define ESP8266_RX_FRAMING (UINT32_C(1) << 2)
/** @brief UART noise error. */
#define ESP8266_RX_NOISE (UINT32_C(1) << 3)
/** @brief Asynchronous backend failure, including delayed TX errors. */
#define ESP8266_IO_ASYNC_ERROR (UINT32_C(1) << 4)
/** @brief UART parity error. */
#define ESP8266_RX_PARITY (UINT32_C(1) << 5)
/** @brief All defined sticky fault flags. Unknown flags also invalidate stream trust. */
#define ESP8266_IO_FAULT_ALL UINT32_C(0x3f)

/** @brief Result of one RX copy or status-only observation. */
typedef struct {
    size_t count; /**< Bytes copied; never greater than destination capacity. */
    uint32_t faults; /**< Sticky fault snapshot; any nonzero value invalidates this batch. */
    esp8266_io_status_t status; /**< Backend operation result. */
} esp8266_rx_result_t;

/** @brief Result of one copy-accept TX attempt. */
typedef struct {
    size_t accepted; /**< Definitely accepted prefix, not necessarily transmitted. */
    esp8266_io_status_t status; /**< Backend operation result. */
} esp8266_tx_result_t;

/**
 * @brief Copies a bounded prefix of queued UART RX bytes and observes sticky faults.
 * @param[in] context Application-owned backend context.
 * @param[out] destination Writable storage; NULL only when capacity is zero.
 * @param[in] capacity Maximum bytes to copy, including zero for status-only observation.
 * @return OK with count in 0..capacity and fault snapshot, BUSY with zero count/faults,
 *     or ERROR with count at most capacity; the core discards the batch on error or fault.
 * @note A zero-capacity call never consumes bytes. OK can report no bytes. BUSY has no
 *     side effects and must not hide a pending fault. The backend synchronizes the copy,
 *     fault snapshot and acknowledgment with its producer; faults not reported remain sticky.
 * @warning No pointer retention. A byte gap during a copy must be reported with that batch;
 *     an observed fault cannot be silently cleared or replaced by a clean result.
 */
typedef esp8266_rx_result_t (*esp8266_port_read_rx_t)(
    void *context,
    uint8_t *destination,
    size_t capacity
);

/**
 * @brief Copies or fully consumes an in-order TX prefix before returning.
 * @param[in] context Backend context.
 * @param[in] source Read-only bytes; valid for this invocation only.
 * @param[in] length Number of offered bytes; positive.
 * @return OK with accepted in 0..length, BUSY with accepted=0 and no side effects,
 *     or ERROR with the definitely accepted prefix (wire activity may remain uncertain).
 * @warning Never access source after return, including error paths. A DMA backend must
 *     stage data in its own storage or complete the read before return. No silent loss of
 *     accepted bytes; surface asynchronous TX failures via the sticky RX fault channel.
 * @note Acceptance is neither physical wire completion nor firmware acknowledgment.
 */
typedef esp8266_tx_result_t (*esp8266_port_write_tx_t)(
    void *context,
    const uint8_t *source,
    size_t length
);

/**
 * @brief Reads the monotonically advancing modulo-2^32 millisecond clock.
 * @param[in] context Backend context.
 * @return Current coherent timestamp, including zero as a valid value.
 * @note Intervals and service gaps must be shorter than 2^31 ms. No reset or clock
 *     discontinuity while bound; provide coherent reads on narrow MCUs and account for sleep.
 */
typedef uint32_t (*esp8266_port_now_ms_t)(void *context);

/** @brief Mandatory operations; every callback must be non-NULL. */
typedef struct {
    esp8266_port_read_rx_t read_rx; /**< Bounded byte copy and fault observation. */
    esp8266_port_write_tx_t write_tx; /**< Bounded copy-accept TX. */
    esp8266_port_now_ms_t now_ms; /**< Monotonic timebase. */
} esp8266_required_ops_t;

/**
 * @brief Sets a logical board control state, without blocking or implicit pulse generation.
 * @param[in] context Backend context.
 * @param[in] value Requested logical state, interpreted by the named operation.
 * @return OK when the requested logical state is established, BUSY when not accepted,
 *     or ERROR when establishment failed or cannot be proven.
 * @note Idempotent. BUSY must not initiate a new transition. Backend enforces electrical
 *     interlocks and any fine timing; a GPIO write alone does not prove a power-rail state.
 */
typedef esp8266_io_status_t (*esp8266_port_set_control_t)(void *context, bool value);

/**
 * @brief Reconfigures only the host UART as part of a coordinated profile procedure.
 * @param[in] context Backend context.
 * @param[in] config Requested settings, borrowed until return only.
 * @return OK when applied, BUSY with no new change, or ERROR if state is uncertain.
 * @pre Old TX is proven quiescent; the profile owns the firmware-side transition and RX boundary.
 * @warning Idempotent; no AT commands or implicit module resets. Never retain config pointer.
 */
typedef esp8266_io_status_t (*esp8266_port_configure_uart_t)(
    void *context,
    const esp8266_uart_config_t *config
);

/**
 * @brief Requests abort of pending backend TX, without waiting.
 * @param[in] context Backend context.
 * @return OK when abort request is accepted, BUSY if not accepted, or ERROR on failure.
 * @warning Idempotent. OK does not prove wire idle or undo accepted bytes. Completion must
 *     be established separately; canceled accepted data invalidates uncertain transactions.
 */
typedef esp8266_io_status_t (*esp8266_port_request_abort_t)(void *context);

/**
 * @brief Observes whether old TX can no longer reach the module.
 * @param[in] context Backend context.
 * @return OK only when queue, DMA/ISR, FIFO and shift register are empty or otherwise
 *     proven incapable of transmitting old data; BUSY while pending; ERROR if unknown.
 * @note No new transmission or abort is initiated. Exclusive stream ownership is required.
 * @warning DMA complete, FIFO empty and elapsed time alone are not sufficient evidence.
 */
typedef esp8266_io_status_t (*esp8266_port_query_tx_idle_t)(void *context);

/**
 * @brief Observes immediate RX work without removing bytes or acknowledging faults.
 * @param[in] context Backend context.
 * @return True if queued bytes or sticky faults require service; false otherwise.
 * @note Race-safe conservative hint, not a notification registration or future wake guarantee.
 *     The application must provide periodic service even if a notification is lost.
 */
typedef bool (*esp8266_port_has_rx_work_t)(void *context);

/**
 * @brief Retires the previous RX epoch while the selected actuator holds the module inactive.
 * @return OK only if no old byte or old producer can subsequently enter RX; BUSY if retirement
 *     is incomplete; ERROR if a clean boundary cannot be established.
 * @details Backend owns synchronization of DMA/ISR, UART/FIFO, software queues and old sticky
 *     faults. Prepare reception before returning OK; preserve subsequent boot bytes and faults.
 *     No implicit actuator action, TX or blocking. Zero-count read alone is insufficient.
 */
typedef esp8266_io_status_t (*esp8266_port_retire_rx_t)(void *context);

/**
 * @brief Qualify this boot epoch before any AT probe is transmitted.
 * @return OK only when firmware startup, normal AT command mode and a clean command
 *     RX boundary are established; BUSY while evidence is incomplete; ERROR on failure,
 *     an RX fault or ambiguous mode.
 * @pre Physical control released and supply guard complete, old TX/RX retired; or
 *     software-reset epoch armed, complete AT+RST accepted, and reset TX retired.
 *     In the software case, consume only attributable reset response/boot traffic;
 *     prove a new boot since epoch arming, not merely an old OK or ready.
 * @details Application/backend owns board-specific provisioning and boot observation.
 *     May consume bounded boot-only traffic until the boundary is established. Must
 *     preserve subsequent command-stream bytes/faults and never silently discard faults.
 *     OK excludes saved passthrough, outstanding operations/responses and ambiguous
 *     binary framing. A ready line, elapsed delay, empty queue or GPIO state alone is
 *     insufficient. No TX, actuator change, implicit reset or blocking; BUSY is not proof.
 *     Must qualify the current boot, never reuse evidence from an earlier epoch.
 */
typedef esp8266_io_status_t (*esp8266_port_qualify_boot_t)(void *context);

/**
 * @brief Arm software-reset observation before the first AT+RST byte is offered.
 * @return OK on a fresh epoch with old RX boundary proven; BUSY if not yet safe;
 *     ERROR on fault, ambiguity or inability to qualify.
 * @details Nonblocking, no TX, reset, actuator action, or destructive RX flush.
 *     Do not consume command-stream data or hide UART faults. On OK retain new
 *     reset/boot evidence until qualify_boot observes it, even if reboot occurs
 *     before TX retirement. Normal read_rx remains usable through command TX;
 *     before complete acceptance the core may consume an exact in-order echo
 *     prefix limited to accepted TX bytes. After complete acceptance qualify_boot
 *     owns any unread echo suffix and reset/boot traffic. The backend must track
 *     its own RX history to attribute a suffix, or fail closed if ambiguous.
 *     Echo alone is never evidence of a new boot.
 *     No assumption that elapsed time or a stale ready token proves reboot.
 *     Re-arming after a fault/physical recovery must invalidate abandoned epochs.
 */
typedef esp8266_io_status_t (*esp8266_port_prepare_software_reset_t)(void *context);

/** @brief Optional operations; the capability mask authorizes their use. */
typedef struct {
    esp8266_port_set_control_t set_enabled; /**< True enables the chip, false disables. */
    esp8266_port_set_control_t set_reset_asserted; /**< True asserts physical reset. */
    esp8266_port_set_control_t set_powered; /**< True establishes supply, false removes it. */
#if ESP8266_ENABLE_BOOT_MANAGEMENT
    esp8266_port_set_control_t set_bootloader; /**< True selects bootloader straps, not reset. */
#endif
#if ESP8266_ENABLE_UART_RECONFIGURATION
    esp8266_port_configure_uart_t configure_uart; /**< Coordinated host UART update. */
#endif
    esp8266_port_request_abort_t request_abort; /**< Request TX abort. */
    esp8266_port_query_tx_idle_t query_tx_idle; /**< Establish TX quiescence evidence. */
    esp8266_port_has_rx_work_t has_rx_work; /**< Non-consuming service hint. */
    esp8266_port_retire_rx_t retire_rx; /**< Establish RX epoch boundary. */
    esp8266_port_qualify_boot_t qualify_boot; /**< Establish post-boot command boundary. */
    esp8266_port_prepare_software_reset_t prepare_software_reset; /**< Arm new reset observation. */
} esp8266_optional_ops_t;

/**
 * @brief Board-qualified conservative scheduler guards, in milliseconds.
 * @details For each selected physical recovery method, its required hold/settling guards must
 *     be in 1..ESP8266_INTERVAL_MAX. Unused guards may be zero. Values must include clock
 *     quantization and board tolerances; core waits from confirmed logical transition.
 * @warning These are not universal ESP8266 electrical minima. Backend independently enforces
 *     sub-ms requirements, rail discharge, safe strap sequence and back-powering prevention.
 */
typedef struct {
    uint32_t reset_hold_ms; /**< Minimum scheduled reset assertion interval. */
    uint32_t enable_hold_ms; /**< Minimum scheduled chip disable interval. */
    uint32_t power_off_ms; /**< Minimum scheduled actual supply-off interval. */
    uint32_t power_settle_ms; /**< Minimum guard after supply is established. */
} esp8266_port_timing_t;

/**
 * @brief Immutable application-owned hardware descriptor.
 * @details Unknown capability bits are invalid. Declared operation bits require matching callbacks;
 *     disabled boot/reconfiguration builds reject their corresponding bits. Extra callbacks whose
 *     bits are clear are not used. Flow needs no callback; flow_available records wired directions,
 *     and is zero if HW_FLOW is clear. Requested UART flow must be a subset of flow_available.
 * @note Initialization only binds and validates this descriptor. The application establishes
 *     initial UART settings and backend ownership before start. Physical recovery additionally
 *     requires old TX quiescence, stale RX retirement and current boot qualification.
 * @warning All translation units must share the same build configuration. Do not copy/mutate
 *     a live backend descriptor or share its AT byte stream with another instance.
 */
typedef struct {
    void *context; /**< Application-owned context; NULL if supported by callbacks. */
    esp8266_required_ops_t required; /**< Mandatory backend operations. */
    esp8266_optional_ops_t optional; /**< Optional backend operations. */
    esp8266_port_timing_t timing; /**< Board-specific recovery guards. */
    uint32_t capabilities; /**< Declared ESP8266_HW_* flags. */
    uint32_t flow_available; /**< Wired, usable host ESP8266_FLOW_* directions. */
} esp8266_port_t;

#endif /* ESP8266_PORT_H */
