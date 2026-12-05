# Software architecture and design review

Status: architecture approved by owner on 2026-12-05; ESP-01 infrastructure implemented. Subsequent parser, engine and profile designs remain forward contracts.

## Reference review

THVD1450 reference snapshot f1870701fe92e56b5c34b1d4d898d22a5210efa3 (tree), reviewed architecture, requirements, port/public/config headers, API review, tests README and CI workflow: https://github.com/sajjadiam/thvd1450-driver/tree/main . Adopt unified port, bounded owner context, borrowed-memory contracts, independent TX feed/wire/quiescence evidence, terminal retention and separate HIL evidence. Do not copy RS-485 DE/nRE, microsecond switching guards or its transport state machine: AT is a stateful, untagged, full-duplex byte stream.

## Approved decisions

| ID | Decision and rationale |
| --- | --- |
| A01 | One portable core with logical parser, transaction engine and profile boundaries; no vendor backend in src |
| A02 | Single owner calls APIs; backend alone synchronizes ISR/DMA; no internal scheduler or locks |
| A03 | Pull RX and copy-accept TX backend contract (see API); two mandatory UART callbacks plus clock; optional lossless notification hint |
| A04 | One active AT transaction; no command queue initially; reserve terminal mailbox at admission |
| A05 | Explicit sync provenance; no quiet-time or bare AT/OK heuristic after ambiguous termination |
| A06 | Caller-allocated typed handle, workspace and bounded buffers; no opaque byte alignment tricks, no heap |
| A07 | 32-bit millisecond monotonic tick, half-range deadline intervals; port owns hardware pulse timing where sub-ms precision required |
| A08 | Separate H hardware, F firmware and S software capability sets; operation also needs valid state and policy |
| A09 | Initial profile target ESP-AT v2.3.0.0 ESP8266; no automatic equivalence with older versions |
| A10 | Normal AT mode only; passive RX preferred for bounded TCP pulls but not forced; no automatic fallback |
| A11 | No auto replay for ambiguous sends, configuration or other non-idempotent operations |
| A12 | Initial attach requires explicit clean-session assertion or controlled reset; unknown firmware restricted to identification |

## Layering

```text
Application -> public API -> optional Wi-Fi / network / custom modules
                         -> AT transaction engine <-> profile grammar
                         -> streaming parser      <-> profile grammar
                         -> esp8266_port.h -> application UART / clock / optional controls
ISR / DMA -> application backend only
```

Logical boundaries do not require one file each. Proposed source layout: esp8266.h/.c, esp8266_port.h, esp8266_config.h, esp8266_parser.h/.c, esp8266_profile.h/.c; add feature modules only as needed. CMake, mocks, host tests, fuzz target and CI appear with executable code.

## Independent capability axes

H: ENABLE, RESET, POWER_CONTROL, BOOT_CONTROL, UART_FLOW_CONTROL, UART_RECONFIGURE, UART_ABORT, UART_TX_QUIESCENCE, UART_RX_NOTIFICATION. F: BASE_AT, GMR, NORMAL_MODE, ACTIVE_RX, PASSIVE_RX_TCP, PASSIVE_RX_UDP, TCP_CLIENT, TCP_SERVER, UDP, MULTI_LINK, REMOTE_ENDPOINT, UART_CUR, PERSISTENCE_CONTROL, TLS_CLIENT. S: WIFI, TCP, UDP, PASSIVE_RX, CUSTOM_AT, DIAGNOSTICS, BOOT_MANAGEMENT, future TLS. Use separate uint32_t masks initially; unknown bits rejected. A valid feature requires compiled support, profile grammar/capability, required hardware and runtime state. No artificial callbacks. A capability may exist without a currently enabled policy; unsupported optional functions must not disable base AT.

Compile time selects features and storage layout; all translation units must share configuration. Initialization copies scalar config and retains immutable descriptors/buffers; validate all lengths, mask/callback coherence, timings and feature dependencies before hardware side effects. Runtime changes serialized and only admitted in valid state. UART and parser-affecting changes are transactions, not assignments. Software flags do not prove firmware support.

## Lifecycle and engine

Lifecycle: UNINITIALIZED -> UNSYNCHRONIZED -> PROBING -> READY -> RECOVERING -> READY or FAULT. READY requires confirmed session assumptions, known profile and parser/connection mode. Unknown profile stays restricted to identification; no network commands. Transaction state is orthogonal: IDLE -> CMD_TX -> WAIT_RESPONSE; send additionally WAIT_PROMPT -> PAYLOAD_TX -> WAIT_SEND_RESULT -> TERMINAL. Responses can arrive during CMD_TX/PAYLOAD_TX; classify only against an armed phase, retain valid early responses, do not report success until TX obligations met. Prompt is not a generic line terminator. URCs processed in every textual phase; binary state takes precedence over all tokens. Terminal errors have precedence over apparent success in same observation batch.

A timeout/cancel before any accepted bytes may end locally. Once bytes accepted, distinguish proven terminal response, unknown outcome and lost stream framing. Unknown outcome cannot be resolved by a subsequent untagged OK. No retry until a trustworthy boundary (controlled reset with backend TX quiescence, stale RX retirement and profile-defined boot/handshake evidence; or a separately proven profile-specific procedure). Software AT+RST only when command-mode synchronization already established. UART-only without proof enters FAULT, retaining diagnostic context. No automatic replay. An unexpected ready outside payload invalidates link/session state and fails in-flight work; it is not sufficient alone to prove clean startup if loss or ambiguous TX exists.

Recovery order is caller policy, finite attempts and deadlines. EN and RST are resets, not power cycling; power callback must actually switch the rail. Never change boot straps implicitly. Before reset/reconfiguration ensure old TX cannot resume; if impossible, FAULT and require external intervention. The port guarantees electrical behavior, not the core.

## Parser

States TEXT, HEADER (incremental profile grammar), BINARY(n), DISCARD_BINARY(n) for known valid but unsupported size, LOST. Decimal accumulation checks digit and (limit-digit)/10 before multiply; separate wire length limit and caller buffer capacity. Never seek OK or CRLF inside known binary body; discard exact byte count if delivery refused, with explicit loss indication. Unknown length, overflow or RX gap -> LOST. No unbounded scan or memmove of accumulated stream. Handle CR/LF split, prefix splits, quoted endpoint fields, prompt context and URCs. Profile/negotiated mode chooses grammar; do not guess from payload. Cap line/header length and frame completion time; deadlines cannot restore alignment by themselves.

## Scheduling and memory

One process invocation is limited by RX bytes, TX bytes, state transitions and emitted records; check deadline/control progress independently of RX volume. Zero RX budget does not suppress timer work. The exact mandatory positive transition budget and precedence of RX versus expired deadlines are specified in API. Time comparisons use unsigned modular arithmetic; deadlines shorter than 2^31 ms and service gap <2^31 ms are required. No signed overflow or implementation-defined unsigned-to-signed casts.

Handle contains parser and engine state, reserved terminal mailbox, pointers/capacities and optional feature state. Workspace holds line/header and command staging, optional RX ring/queue, connection records and payload chunks as needed. Avoid full-frame buffering and per-link full-size buffers. Backend RX storage is separate and application owned. Measure sizeof, map, stack and worst-case process time; no target ABI or resource numbers promised.

For UART with frame length b bits, byte rate <= baud/b; a conservative RX capacity must cover ceil(baud * worst_service_gap_s / b) plus prior occupancy, backend burst and in-flight margin. Sustained service rate must exceed sustained arrival rate. At 115200 8N1, 10 ms consumes 116 bytes rounded up before margins (calculation, not measurement). Without flow control active RX can lose data despite bounded processing.

## Network and security

TCP is a stream; SEND OK is not remote application acknowledgement. Link slots carry host generations; firmware numeric IDs can be reused; stale host handles rejected. Wire URCs have no generation, so ambiguous stale close/open requires reconciliation or invalidation, not trusting host IDs. UDP datagram boundaries must be proven with documented grammar and HIL before exposing datagram guarantees. Passive TCP backpressure is not UDP reliability. No automatic restoration/replay of old payloads. Escaping is profile-specific, CR/LF injection rejected, credentials excluded from diagnostics; persistent writes require explicit policy.

## Approval and remaining design gates

Owner approved copy-accept TX, millisecond timebase, trusted attach/reset requirements, first profile target, and terminal mailbox policy on 2026-12-05. Confirm initial module/firmware and board later for HIL. Datasheet/module-specific electrical timing, full NONOS grammar, UDP datagram semantics and exact UART reconfiguration transition remain open. No complete driver or HIL claim.

## ESP-01 implementation boundary

The actual API is the four functions in esp8266.h; initialization validates and binds, process samples sticky UART faults only, snapshot reports state, and deinit releases the binding. Firmware capabilities remain zero even when an explicit target profile is selected. No READY transition, AT I/O, GPIO operation, recovery or parser deadline is implemented. The time helpers are tested independently. The software feature mask currently contains only optional diagnostics; hardware callback presence does not imply implementation of the corresponding operation. Deferred settings are not silently accepted as functioning features.
