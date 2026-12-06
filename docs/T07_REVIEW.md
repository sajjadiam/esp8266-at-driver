# ESP-03 T07 — Cancellation and late-response safety

Status: local review, not pushed. Approved baseline: `8d5a3e736b297efc41ffc6bfabf841e17a35494d` (T06). GitHub Actions for that commit completed successfully.

## Scope and evidence

- `src/esp8266.c`: adds two internal helpers using the existing T05 publisher, T06 qualified READY/token-boundary check and state notification. Immediate public cancellation is unchanged.
- `src/esp8266_transaction.h`: documents internal contracts and caller ordering.
- `tests/host/test_stop.c`: injected phase/exposure/deadline matrix, rejection checks, every lexical kind in both idle mailbox states and actual Submit/TX/cancel/late RX chains.
- CMake and `run_tests.sh`: register the new test. `run_t07_review.sh` reproduces the targeted runs, default CTest and header/target syntax checks. `test-results.txt` is the actual run log.
- No changes to public headers, port, parser, classifier, T03/T04 executor, existing tests or handle layout.

References: [ESP-AT v2.3 ESP8266 AT messages](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html#at-messages) specifies generic OK/ERROR, send results and active reports, not a transaction ID echoed on the wire. The local conservative policy is an engineering decision, not a firmware-defined cancellation procedure. See `T01_REVIEW.md` for TX copy-accept and quiescence, `T05_REVIEW.md` for terminal ownership, and `T06_REVIEW.md` for URC state dispatch.

## Contract

`esp8266_transaction_stop_step(handle, now)` observes a reserved transaction's deferred stop request or its absolute phase/overall deadlines. No request and no expired deadline: PENDING without mutation. At the same observation, expiration wins over deferred cancellation. Immediate pre-wire public cancel behavior is unchanged. The existing strict unexposed predicate is the only basis for NOT_EXECUTED: COMMAND_TX, zero command/payload/response progress, no wire exposure and no outstanding TX quiescence. Otherwise UNKNOWN. Publish exactly once through the common publisher. UNKNOWN makes the session untrusted, parser LOST, network table invalid; discard retained RX indices after publication. Do not clear the backend queue or TX uncertainty, send escape sequences, abort, replay or establish a session. No port/clock/provider callback; optional diagnostic callbacks may run during publication.

`esp8266_transaction_unclaimed_line(handle, response, now)` is for a freshly classified complete LINE at a qualified READY boundary, after URC and any explicitly qualified idle-line policy, with EMPTY/IDLE or PENDING/TERMINAL ownership. Known URCs must be routed to T06 instead. Any other unclaimed line, including unknown INFORMATION, invalidates the boundary, drops retained chunk indices and notifies the state change, without changing an existing terminal result. No new fault is latched here; the executor owns escalation. Unknown INFORMATION is intentionally not ignored indiscriminately.

## Executor prerequisites (not yet implemented)

Observe port faults and parser guard first. Resolve stop before normal response qualification or TX. While LOST, normal I/O only observes faults and parser never recognizes late bytes. Recovery must establish both backend retirement and a qualified protocol boundary; quiet time, consuming the terminal mailbox, or TX idle alone is insufficient. A minimal port with uncertain TX can lack proof of retirement; do not silently bypass that limitation. Stop helper assumes fault ordering by its caller. The unclaimed-line helper is not for RESERVED transactions: the future executor must reject unexpected responses during COMMAND_TX and before a trustworthy phase, drain/qualify pre-existing RX before first TX, handle unclaimed prompts/framing errors and protect against late replies crossing an admission boundary. Generic AT responses do not prove transaction identity. No claim of arbitrary firmware duplicate-response detection after a new command has already been transmitted. Full public `esp8266_process`, cancellation integration there, root fault latching, physical recovery, bootstrap and HIL remain open.

## Actual validation

Run `./run_t07_review.sh` from this directory. GCC 14.2 and Clang 17 strict C11 with ASan/UBSan, nonrecovering. Six targeted stop runs (default/minimal/full each compiler), 180 stop combinations per run (10 phase/exposure variants x 6 triggers x 3 observation times), 11 rejection cases per run including NULL, 38 unclaimed lexical token/mailbox combinations per run. Six runs each of cancel, terminal and transaction regressions. Four active targeted runs each execute six actual admission chains (BUSY/0, OK/0, deferred cancel/timeout, partial TX, idle/pending late line); minimal excludes custom AT API integration. Initial successful result in the late-line chain is injected as a qualified classifier result; later duplicate line uses fake RX, parser and classifier. These are synthetic READY fixtures, not a full module emulator. Default CTest: 32/32 per compiler, 64 total (some optional test bodies excluded by configuration). Sixteen independent header checks (8 per compiler); six freestanding syntax-only checks (AVR, Cortex-M0+, RV32IMAC, minimal/full). No reported sanitizer failures. No complete optional configuration matrix rerun, target link, hardware, WCET or stack measurements.

## Review hashes (Git blob SHA-1)

- `src/esp8266.c`: `9702f3aa880e1444a3d8df56f404bb8a24736f9a`
- `src/esp8266_transaction.h`: `68d61343749abbed5c0183a8a5fb312fe129acd3`
- `tests/host/test_stop.c`: `2242c8f54f539f8019e9bce17f88c340c544e7dc`
- `CMakeLists.txt`: `43ef08fcf8d83dd5890465c62e6145f410943ec3`
- `run_tests.sh`: `428bc17865a8b9f140a9c2e36151ea137cb54271`
- `run_t07_review.sh`: `9c81e9ead71c2eefb6497afb904a5ef13c2111b4`
