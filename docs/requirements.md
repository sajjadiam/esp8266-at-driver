# Requirements and acceptance criteria

Status: approved ESP-00 baseline; see [current requirements traceability](ESP08B4_TRACEABILITY.md) for implementation and evidence gaps. SHALL denotes a project requirement, not a vendor guarantee. The identifiers below are stable traceability groups. See tests/README.md for actual evidence.

| ID | Requirement | Acceptance evidence |
| --- | --- | --- |
| R01 | ISO C11, no heap, VLA, recursion, hidden mutable globals, blocking delay, vendor HAL/CMSIS or RTOS dependency in core | GCC/Clang strict warnings; source audit; ARM Cortex-M compile; ARMCLANG 6 when available |
| R02 | UART and monotonic time only mandatory; EN, reset, power, boot control, flow control and reconfiguration optional | UART-only mock; each optional capability alone and combined; invalid callback combinations rejected before side effects |
| R03 | Single owner, multiple independent instances, application-owned buffers | Two instances with identical local operation IDs, different clocks/ports; ISR/backend ownership tests |
| R04 | Bounded cooperative processing and modular deadlines | Continuous input; budgets 0/1/max; wrap at UINT32_MAX; timeout at exact boundary; no starvation |
| R05 | Incremental binary-safe parser, O(n), checked arithmetic | Every split of representative frames, all 256 values, embedded control words, coalesced URCs, malformed/overflow lengths, overlong lines, RX loss, fuzz |
| R06 | At most one AT transaction; separate admission, terminal outcome and TX ownership | Partial TX, BUSY, early RX, stale TX generations, cancellation, late response, missing prompt, SEND FAIL, unread terminal retention |
| R07 | No false synchronization after loss or ambiguous termination | Late OK after timeout, UART overrun within payload, unexpected ready; UART-only fault and explicit recovery; no new transaction until proved synchronized |
| R08 | Bounded recovery by application-selected capability and policy | EN-only, reset-only, power-only, disabled auto recovery, failed reset, stuck TX, exhausted attempts; no ambiguous replay |
| R09 | Firmware-specific grammar and capability gating | Profile fixtures for documented versions; unknown GMR fails closed; explicit mismatch and unsupported features rejected |
| R10 | Compile-time feature removal, init-time configuration, controlled runtime changes | Minimal versus full configuration builds, dependency validation, actual map/sizeof measurements |
| R11 | Explicit storage lifetime and bounded overflow behavior | Guarded buffers, capacity zero and boundary cases, terminal queue pressure, backend release after error; no silent RX loss |
| R12 | Normal-mode Wi-Fi optional, no unsolicited persistent writes or credential logs | STA/AP/mixed, scan/join/leave, reconnect policy, escaped or rejected parameters, persistence tests |
| R13 | Generic TCP client/server and UDP, binary transport, per-link generation | Single/multi link, close/reopen, stale handle rejection, stream fragmentation, UDP boundary evidence before datagram API claim |
| R14 | Active/passive RX selectable when supported; backpressure and loss reported | Passive notification and pull, close deferral, full buffer, active burst, UDP loss |
| R15 | Optional custom commands use same transaction engine and explicit effects | Reject parser-changing unknown commands by default; state invalidation, bounded response, no raw UART bypass |
| R16 | Optional diagnostics, no secrets, meaningful error taxonomy | Disabled build, saturation/wrap policy, redaction, fault context |
| R17 | Actual host/HIL/resource evidence separate; no unsupported compatibility claims | Exact-checkout CI, reproducible HIL record, map, stack and CPU measurements, release owner approval |

## Scope and ordering

ESP-01 portable infrastructure; ESP-02 parser; ESP-03 transaction engine; ESP-04 firmware profiles; ESP-05 Wi-Fi; ESP-06 network; ESP-07 robustness; ESP-08 HIL; ESP-09 release candidate. TLS, MQTT, HTTP, DNS, SNTP, ping, SmartConfig, sleep, bootloader, firmware update and transparent mode are future candidates, not commitments. No application protocol (e.g. Modbus), motor control or cloud business logic in core.

Baseline assumptions: exclusive AT command UART, known host UART configuration, normal AT mode and a trusted application establishing initial protocol state or providing a reset boundary. Bootloader mode and arbitrary attachment to an active unknown session are not baseline operating states.

Detailed architecture and API contracts define behavior; test strategy defines evidence. No end-to-end requirement is marked passed based solely on ESP-01 infrastructure.

## ESP-01 evidence mapping

R01: local GCC/Clang strict C11 and sanitizers; Cortex-M0+ compile only. R02: all 512 capability masks accepted with coherent callbacks, each required callback omission rejected, UART-only valid. R03: two independent bindings and copied scalar config. R04: status-only process bounded to one callback, modular helper boundaries tested; continuous-stream scheduling and live timeout handling pending. R09/R10: unknown firmware remains zero, diagnostic compile switch and feature-mask validation tested. R11/R16: first fault retained, optional counter exercised; full buffer ownership and event queue tests pending. All remaining requirements need later stages and HIL evidence.
