# API 07 — esp8266_cancel review

Baseline: approved API 06 package. APIs 03–07 remain local; no GitHub mutation. The source prefix through API 06 is unchanged apart from the file brief; prior tests and config/port headers are unchanged. The new mandatory `wire_exposed` field and cancellation policy are proposed for approval.

## Contract

- Serialized owner only, no reentry/ISR. A nonzero matching ID and RESERVED terminal mailbox are required. No matching active operation (including a result already published) returns ERROR_NO_DATA; invalid arguments, uninitialized instance and inconsistent binding/phase have distinct errors. Rejected calls do not mutate any instance or caller memory.
- Immediate NOT_EXECUTED only for initial COMMAND_TX, zero command/payload/response progress, no historical possible wire exposure, and no unresolved old TX. Return PENDING (request accepted, not the terminal status), publish CANCELED/NOT_EXECUTED, record phase/session/ID and time, clear transaction descriptors/deadlines, leave TERMINAL and PENDING mailbox. Existing parser state, session trust, fault, last_error, buffers, and next ID remain unchanged. No UART/GPIO/provider callback. One clock sample; optional completion log/event/statistics. This is not a secure erase.
- In all other active phases preserve the original phase, counters, deadline and all ownership; set cancel_requested. Repeated deferred requests are idempotent and do not call the clock, emit a notification or change the deadline. CANCELING is treated as an already accepted request. This increment cannot complete the deferred request, because process/transaction engine is not implemented.
- The future engine must observe cancellation before any further TX/provider calls. Resolve late response, already accepted backend bytes and a potential module payload wait with a trustworthy boundary (or invalidate synchronization/recover/fault). Do not replay commands or clear quiescence on cancellation. Cancellation after exposure does not prove a remote operation stopped. UNKNOWN is required if the operation outcome cannot be established. Do not release descriptors until terminal publication.
- `wire_exposed` is sticky for the entire accepted public operation, not just the current internal command. The engine must arm it before write_tx and may restore the previous value only on a guaranteed no-effect return. UART idle is not evidence that no earlier bytes reached the module. This is independent of `tx_quiescence_required`. API 06 initializes the new field through its existing zero-initialized context. There is no TX implementation in this increment to exercise flag arming on real traffic.
- Immediate pre-wire cancellation wins over a deadline not yet observed by process. A terminal result already published wins over a later cancellation. API 08 will consume the result, clear the mailbox and make the transaction IDLE. Until API 08 is implemented the immediate result cannot be consumed through the public API; further submit/deinit correctly remains BUSY.
- Optional completed and canceled counters saturate; canceled does not increment failed. Durations use modulo-32-bit time subject to the existing observation interval contract. Full event queues report loss without affecting terminal publication. Logging carries no raw command or payload. No new configuration switches.

## Verification

Reproduce on Linux with `./run_tests.sh` and default CMake/CTest with both GCC and Clang, optionally `-DESP8266_SANITIZERS=ON`. See `test-results.txt` for current run output.

- GCC 14.2 and Clang 17: 78 previous test executions/build checks (including two excluded submit builds), plus 12 cancel executions over default/minimal/full/UDP/TLS/no-table. Host tests use strict C11 and ASan/UBSan.
- Each cancel test runs 191 injected deferred phase/progress combinations, rejection checks, immediate publication, stale ID, wrap-around, untouched memory, event capacity and statistics saturation when compiled, and an actual submit/cancel sequence with synthetic qualified READY state when CUSTOM_AT is compiled.
- CMake/CTest default: 7/7 per compiler, 14 total. Freestanding Cortex-M0+, RV32IMAC and AVR: minimal/full syntax checks only (6 total).
- API 01–06 function bodies and previous tests unchanged; config and port headers byte-identical. No target execution, UART transmission, HIL, stack/WCET or full target link. Injected states test admission/cancellation logic, not firmware behavior or reachable phase coverage. Deferred resolution remains to be implemented with process.

Next increment: API 08 (`esp8266_take_result`), subject to owner approval. No commit was created.
