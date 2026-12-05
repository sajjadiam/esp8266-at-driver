# Proposed public API and hardware port contract

Status: design proposal, not a published header or ABI. Names are provisional.

## Port contract (esp8266_port.h)

Mandatory clock callback returns modulo-2^32 milliseconds, never stops or resets while initialized. All callbacks are bounded and non-blocking, invoked only by owner. Application configures peripherals. Core does not call ISR functions. Proposed mandatory operations:

```c
typedef enum {
    ESP8266_IO_OK, ESP8266_IO_BUSY, ESP8266_IO_ERROR
} esp8266_io_status_t;

typedef struct {
    size_t count;
    uint32_t faults; /* sticky RX loss, overrun, framing, noise, backend */
    esp8266_io_status_t status;
} esp8266_rx_result_t;

typedef struct {
    size_t accepted;
    esp8266_io_status_t status;
} esp8266_tx_result_t;

typedef struct {
    esp8266_rx_result_t (*read_rx)(void *ctx, uint8_t *dst, size_t cap);
    esp8266_tx_result_t (*write_tx)(void *ctx, const uint8_t *src, size_t len);
    uint32_t (*now_ms)(void *ctx);
} esp8266_required_ops_t;
```

read_rx copies at most cap bytes into dst; reports sticky faults atomically with count; any loss makes batch unusable for protocol classification. No faults silently cleared or relabeled. OK with zero count means no available data; BUSY means zero/no side effects. ERROR may report count but core discards batch. Faults observed even without bytes (allow cap=0 and dst=NULL for status-only query). Backend owns its ISR/DMA ring; core never reads DMA memory directly.

write_tx copies or fully consumes accepted prefix before return; no source access after return, even on ERROR. OK may accept a prefix; BUSY accepts zero with no side effect; ERROR reports definitely accepted prefix and may mean additional wire activity is uncertain (no new command until resolved). accepted <= len; invalid result is backend fault. Backend preserves byte order and never silently drops accepted bytes; asynchronous failures must be surfaced via read_rx fault/status or optional event snapshot. This choice avoids mandatory TX abort/quiescence for memory safety, not for stream recovery. DMA implementations may copy into backend staging; a future borrowed-buffer extension requires separate ownership API and evidence. TX acceptance is not final stop bit completion. Profile response can establish protocol completion without physical TC; UART changes/reset require explicit quiescence evidence where necessary.

Optional operations (logical groups, signatures finalized in ESP-01):

| Capability | Required callback / guarantee |
| --- | --- |
| UART_ABORT | request_abort(ctx), idempotent and bounded; no promise of wire idle |
| UART_TX_QUIESCENCE | query_tx_idle(ctx) returns idle/pending/error; idle = no queued bytes, no pending DMA/ISR or shift-register data that can later transmit |
| UART_RECONFIGURE | configure_uart(ctx, cfg), bounded idempotent operation, valid only with quiescence and coordinated profile procedure |
| UART_FLOW_CONTROL | application declares actual wired and configured RTS/CTS; configure_uart required only for changing it |
| UART_RX_NOTIFICATION | has_rx_work(ctx), race-safe conservative hint; periodic process required if absent |
| ENABLE / RESET / POWER_CONTROL | set_enabled / set_reset_asserted / set_powered; logical levels; power actually switches rail |
| BOOT_CONTROL | set_boot_mode(ctx, mode), explicitly authorized; application implements safe strap sequence |

Hardware controls return OK only when requested logical state established or timing conservatively bounded; no blocking delay. Board pulse minima and stabilization are config values; sub-ms timing belongs to backend. Reject declared optional capability without required callback, and reject active policy requiring unavailable operations. Flow-control declaration does not require dummy callback. Descriptor retained immutable; context application owned. UART-only recovery unavailable unless external clean session established. Reset/reconfiguration requires explicit TX idle or independently documented external quiescence guarantee; no inference from elapsed time.

## Public API sketch

```c
esp8266_status_t esp8266_init(esp8266_t *dev,
    const esp8266_config_t *cfg, const esp8266_port_t *port);
esp8266_status_t esp8266_start(esp8266_t *dev);
esp8266_status_t esp8266_process(esp8266_t *dev,
    const esp8266_budget_t *budget, esp8266_work_t *work);
esp8266_status_t esp8266_submit(esp8266_t *dev,
    const esp8266_command_t *command, uint32_t *id);
esp8266_status_t esp8266_cancel(esp8266_t *dev, uint32_t id);
esp8266_status_t esp8266_take_event(esp8266_t *dev, esp8266_event_t *event);
esp8266_status_t esp8266_get_state(const esp8266_t *dev,
    esp8266_snapshot_t *state);
bool esp8266_has_pending(const esp8266_t *dev);
esp8266_status_t esp8266_next_deadline(const esp8266_t *dev,
    uint32_t *deadline_ms);
esp8266_status_t esp8266_recover(esp8266_t *dev);
esp8266_status_t esp8266_deinit(esp8266_t *dev);
```

All APIs owner-only, non-reentrant, non-ISR; NULL/invalid arguments rejected without mutation except explicit fault transitions. Fresh typed storage zero-initialized. init validates and binds only; start explicitly initiates attach/probe; no automatic GPIO writes at init. No allocation; handles cannot be copied while initialized. Port and workspace stay valid until deinit succeeds. deinit BUSY while accepted TX, unresolved ownership or active operation; application may externally establish safe shutdown. No public raw UART escape hatch.

submit reserves terminal mailbox and copies command into caller-provided staging before returning ACCEPTED. Payload (later network API) borrowed immutable until all bytes copied/consumed or terminal event; release event and network outcome distinct if early release exposed. Reject BUSY if active transaction or unread terminal; no implicit command queue. cancel records request, never promises rollback. Terminal event consumed by take_event exactly once; terminal reserved slot cannot be overwritten by URCs. URC queue optional bounded; coalescible state updates have snapshot, dropped noncritical events counted; critical state change never silently discarded. Payload delivery uses bounded caller storage, explicit read/consume API in ESP-06; overflow invalidates affected stream or reports data loss.

process budget contains max_rx_bytes, max_tx_bytes, max_transitions, max_events; positive transition budget required, zero byte budget allowed. Check deadlines and fault snapshot before RX parsing, after bounded chunk and before TX admission. At deadline with unprocessed response choose conservative timeout (documented owner scheduling contract), not inferred arrival timestamp. No unlimited loop; every iteration consumes budget or exits. has_pending is conservative hint, not permission for unbounded drain; next_deadline returns NO_DATA when absent. Other API work bounded by configured command/line/queue capacities or O(1); details documented before implementation.

Status categories: ACCEPTED/OK, INVALID_ARGUMENT, INVALID_CONFIGURATION, INVALID_STATE, UNSUPPORTED, BUSY, NO_DATA, TIMEOUT, UART_ERROR, BUFFER_OVERFLOW, PARSER_ERROR, PROTOCOL_ERROR, FIRMWARE_ERROR, CONNECTION_LOST, WIFI_DISCONNECTED, CANCELED, RECOVERY_FAILED, FAULT. Terminal outcome separately records transaction ID, outcome certainty, phase, session epoch and release state. IDs local, never wire correlation; reserve zero; wrap reuse only after retirement, connection/session handle wrap exhaustion policy to be finalized.

## Open points

Finalize typed handle definition, exact callback return types, feature dependencies, event and payload storage sizes, quiescence and external reset acknowledgment contract, explicit known-clean attach assertion, profile-specific UART transition and custom command effects. No public ABI until design approval.
