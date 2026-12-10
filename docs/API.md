# Proposed public API and hardware port contract

Status: historical architecture proposal approved on 2026-12-05. The current implemented headers (esp8266.h, esp8266_port.h and optional port headers) are authoritative. See [command coverage](COMMAND_COVERAGE.md) and the root README for current implementation boundaries. Signatures below are historical design proposals, not a current ABI reference.

## Current parameter-count policy (unreleased)

The API audit in tools/api/api_audit.py enforces a maximum of three
parameters for public functions and four for internal functions (including
static and inline helpers). Public callback typedefs and direct callback
fields have a three-parameter limit, except for the existing
esp8266_rx_callback_t and esp8266_tx_provider_t (four each). These are
explicit compatibility exceptions, not permission for new wide callbacks.
Group only semantically related inputs; do not retain temporary descriptors
or add heap/global state to satisfy the limit. Report resource changes
from actual compiler output rather than inferring savings from arity.

The gate uses Clang AST parameter declarations and canonical callback type
spellings, not source regex. It covers project-prefixed functions in the
nine compiled library translation units and transitively included headers,
with public declarations/callback fields from the API audit's public header
set, across its 13 named feature configurations. It is not exhaustive over
all possible preprocessor assignments or arbitrary unprefixed functions.
The existing run_tests.sh API audit fails on parameter violations.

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

## ESP-01 implemented subset

`esp8266_init`, `esp8266_process`, `esp8266_get_state`, `esp8266_deinit` are implemented. The port type contains three required callbacks and eight optional callback slots, nine hardware capability bits. `ESP8266_HW_FLOW` is a declaration; no dummy callback is required. An optional callback may exist with its bit clear and will not be used. Unknown bits, missing mandatory callbacks and declared capabilities with missing callbacks are invalid configurations. `ESP8266_HW_FLOW` asserts actual configured host-side flow-control lines as requested; board wiring cannot be checked by the core.

Fresh handles must use typed `{0}` initialization, not bytewise assumptions about NULL. `init` performs no backend calls, copies scalar configuration and retains the immutable descriptor and borrowed buffers. Caller ensures valid, nonoverlapping objects and full lifetime; identical line/command pointers rejected, arbitrary partially overlapping storage not detected (portable C cannot in general compare unrelated pointer ranges). Minimum line capacity is one byte and command capacity four bytes at this infrastructure stage, not a promise of sufficient capacity for future profile commands. Invalid init leaves the handle unchanged. The owner must use disjoint output records and not mutate or copy live handles. `deinit` has no hardware side effects in ESP-01.

UART baud must be nonzero; 7/8 data bits, enumerated stop/parity, and valid flow bits accepted. The library rejects 5/6 data bits because the text protocol needs seven-bit ASCII, although the firmware UART supports them. Future binary features require eight data bits. No baud range is claimed until profile/backend validation. Stop and parity enums are host types, not wire values. See [ESP8266 ESP-AT v2.3.0.0 basic AT commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Basic_AT_Commands.html).

`process` currently calls only `read_rx(ctx,NULL,0)` once, with positive transition budget even when all other budgets are zero. The backend must report count=0 and not remove RX data. A clean OK/BUSY returns OK without transitions. A nonzero count, error, invalid status or any fault causes a single transition to FAULT; pure overrun (possibly with loss) under OK is BUFFER_OVERFLOW, otherwise UART_ERROR. Sticky snapshot preserves first fault; further process returns FAULT without backend calls. No event emitted. `work` is zeroed for initialized valid calls; invalid arguments/state leave it untouched. No actual timebase sampling, command admission, TX, parser or recovery yet. `esp8266_time.h` tests wrap-safe arithmetic independently; callers must obey half-range assumptions. `get_state` returns a copy. All four APIs have constant core work (excluding bounded callback execution). No ISR entry point.

Only diagnostics is currently a compiled optional software feature. Default OFF; ON permits selecting `ESP8266_SW_DIAGNOSTICS` at init and exposes a saturating UART fault count. All translation units must share `ESP8266_ENABLE_DIAGNOSTICS` because it affects struct layout. CMake propagates the definition. Firmware capabilities remain zero (unverified) regardless of profile request. Other software bits are rejected. No profile commands, policy-driven recovery or negotiated runtime configuration are implemented in this stage. Future signatures above are intentionally not exposed as stubs.
