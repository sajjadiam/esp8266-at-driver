# ESP-03 T08A — Fault containment and old-TX retirement

Status: local review only. Baseline T07: `432926e261c6770caa04be0472772b992eb591a2`. T08 is intentionally incomplete; this increment does not execute physical reset or establish a session.

## Scope

- `src/esp8266.c`: internal `esp8266_fault_latch()` and `esp8266_recovery_tx_step()`, using the existing T05 publisher, parser guard, state notification, T01 quiescence and recovery admission policy.
- `src/esp8266_recovery.h`: internal contracts. No public header, handle layout, configuration or port changes.
- `tests/host/test_recovery_execution.c`: synthetic bound fixtures for all three mailbox states, first root cause preservation, invalid observations, failed publication containment, all three physical method selections, initial/manual recovery deadline ownership, modulo wrap, BUSY/ERROR and absent callbacks/capabilities.
- CMake and `run_tests.sh`: register test. `run_t08a_review.sh` reproduces the checks recorded in `test-results.txt` (executed in separate batches).

## Contract and engineering decisions

Fault latch accepts a deliberately restricted set of fatal operational statuses, not ordinary API errors. Caller classifies severity and supplies a fresh observation in owner context. Capture first latched cause before any state mutation; `last_error` tracks subsequent operational errors. Invalidate synchronization, set FAULT, set parser LOST, discard retained chunk indices, invalidate network/Wi-Fi observations, terminate initial/manual/automatic recovery scheduling. Do not clear backend TX uncertainty or external caller buffers. Pending terminal results are preserved. A reserved transaction receives UNKNOWN even without demonstrated wire exposure: fault containment does not infer a certain execution outcome. Failed publication leaves the fault latched and the reservation intact. State notifications and terminal diagnostics use existing paths; no new ERROR event producer or fault-specific statistics in this increment. No clock or port I/O in fault latch.

Recovery TX step requires admitted physical recovery, LOST parser, empty mailbox, idle transaction and unexpired initial/manual overall deadline. Optional abort request returns PENDING when accepted; it never clears uncertainty. A later query delegates to T01 quiescence; only a valid idle proof clears the flag. At most one backend callback, no GPIO/clock calls. Caller sequences abort/query, checks post-callback time and faults and escalates returned failures. Success here means TX retirement only, not recovery completion. Methods without required capabilities are rejected. Software reset is intentionally outside this primitive. Repeated BUSY or failure is not automatically retried; caller owns policy.

Reference: `src/esp8266_port.h` (read_rx, request_abort, query_tx_idle, timing and physical recovery contracts), `T01_REVIEW.md`, `T05_REVIEW.md`, `T07_REVIEW.md`, and `API04_REVIEW.md`. The port contract allows an empty RX read without proving all delayed old RX is retired. A future physical recovery design needs a board/backend-qualified RX boundary (including bytes pending in UART/ISR/DMA) before trusting a fresh boot/probe. Do not infer this from TX idle, reset, an empty RX read or quiet time alone. No reset assertion/release, power sequencing, stale RX retirement, bootstrap, profile qualification, recovery retry policy, successful fault clearing or public process executor is implemented here. Fault containment is a callable internal primitive, not yet integrated into all normal error paths. No HIL or target link.

## Actual validation

GCC and Clang, strict C11 and ASan/UBSan nonrecovering. Six targeted runs (default/minimal/full for each compiler), 18 targeted regression runs (recover, stop, terminal), 66 CTest executions (33 per compiler, default; optional bodies may be excluded). Eighteen independent header checks (9 per compiler), six freestanding syntax-only checks (AVR, Cortex-M0+, RV32IMAC minimal/full). No reported sanitizer failures. Synthetic fixtures exercise callback contracts, not actual GPIO, UART wire or module boot. The full optional configuration matrix, target linking, WCET, stack measurements and HIL were not run. Prior T07 CI was still in progress at the time checked.

## Review hashes (Git blob SHA-1)

- `src/esp8266.c`: `2b612b41fb92da3dce454f8356dbb3fd4890a653`
- `src/esp8266_recovery.h`: `7eeaad0b7ae33a2a2dc29dc0ef62e1cfcd541caa`
- `tests/host/test_recovery_execution.c`: `266dd4e995722292b374035ea1b14a09e5ac7c5f`
- `CMakeLists.txt`: `8568b6eb1d9dcab74cf1d7300130ebe6588a65d5`
- `run_tests.sh`: `4a7e19f37c983b0dc3b3c0b18723319f851a6a0c`
- `run_t08a_review.sh`: `48a4c8e895b2277fc6ded79bff8ae9b4651bc323`
