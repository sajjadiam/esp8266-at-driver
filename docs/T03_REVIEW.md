# ESP-03 T03 — Standard command execution review

Status: local review only; not pushed. Baseline approved T02 commit
`82997755174247ee531813c74abbd375175c7991` (GitHub CI success).

## Scope

- `src/esp8266_transaction.c`, `src/esp8266_transaction.h`: internal standard
  OK_ERROR command TX step and pure response qualification. Existing production
  files are byte-identical to the T02 review package.
- `tests/host/test_transaction.c`: fake backend, admission and parser-chain tests.
- CMakeLists.txt and run_tests.sh register the new source and test. The complete
  optional run_tests.sh matrix was not run locally; run_t03_review.sh reproduces
  the executed targeted matrix, default CTest, header and target syntax checks.
- Historical review documents and logs in the archive describe their own stages,
  not reruns for T03. This package is a source/test review, not a release.

## Contract and design decisions

T03 is limited to already admitted standard OK_ERROR transactions. PROMPT_SEND
and CUSTOM are rejected without TX; T04 must revalidate the captured connection
identity and implement the prompt sequence before enabling sends. READY is a
synthetic test fixture, not evidence of an implemented probe.

The caller observes RX faults, guards the parser and supplies a fresh modulo-32
clock sample before each operation. Half-range service contract applies. The
step validates lifecycle, reserved mailbox, nonzero transaction/session identity,
matching session, synchronization, latched fault, armed phase/overall deadlines,
cancellation and qualified ESP-AT 2.2/2.3 grammar. It checks staged command
geometry (including CR/LF). Incomplete or retained RX defers TX; this may reduce
TX throughput or lead to deadline expiry under continuous RX. Invalid/stale
state is not retried automatically.

One bounded TX offer per call, no clock or waiting. Accepted prefix is accounted
on valid backend ERROR as well as OK. Only successful complete acceptance changes
phase to WAIT_RESPONSE and arms response timeout using the supplied pre-callback
clock sample (conservative, not physical-wire timing). Overall deadline remains
unchanged. Neither exposure nor quiescence flags are cleared. Caller must check
faults/time after the callback and before further work. An error must be routed
immediately to fault/cancellation handling; the primitive does not latch it or
publish a terminal record and must not be blindly invoked again.

The response operation is pure and must be called only on a fresh qualified LINE
classification. A final OK or ERROR/qualified FAIL requires full command
acceptance and possible wire exposure, current WAIT_RESPONSE ownership, live
session and deadlines. Information and ordinary URCs return PENDING/UNKNOWN and
must be dispatched separately; they are not permission to ignore state changes.
Ready/restart indicates sync loss; busy, send-specific and malformed tokens are
conservatively protocol errors in this narrow standard command path. A fresh
terminal candidate must be published exactly once by the future executor before
further input. No proof of attribution to an older or newer wire transaction is
possible from lexical matching alone. No TX retirement proof, response storage,
terminal publication, fault publication, recovery, cancellation resolution, URC
state changes, statistics integration or public process implementation is added.

No new persistent instance fields, public APIs, configuration flags, dynamic
allocation, or hardware callbacks beyond the existing single write_tx invocation.
All prior production files unchanged. Completion qualification never calls a port.

## Evidence (final local run)

- GCC and Clang: default/minimal/full, six T03 runs with strict C11 and ASan/UBSan.
- 144 TX-result/budget cases and 16 no-write rejection cases per targeted run
  (864 and 96 executions, respectively), partial TX interleaved with BUSY,
  all response enum values plus one invalid value, deadline wrap/equality.
- Actual esp8266_submit -> T01 write -> P08 LINE -> T02 classify -> T03 candidate
  in four targeted builds with CUSTOM_AT enabled (default/full x two compilers).
  Minimal skips that public-API-specific test. Fake backend and synthetic READY.
- CTest: 28/28 each GCC and Clang (56 total; disabled optional tests may skip logic).
- Seven independent headers per compiler (14 checks).
- Six Clang freestanding syntax checks of the new transaction translation unit:
  AVR, Cortex-M0+, RV32IMAC, minimal/full. No target link/run.
- No HIL, WCET/stack measurement, full optional matrix, independent wire
  attribution proof, or end-to-end live driver execution.

See `test-results.txt` for the actual output. Reproduce with `./run_t03_review.sh`.

## Sources

Approved repository contracts at baseline commit:
- https://github.com/sajjadiam/esp8266-at-driver/blob/82997755174247ee531813c74abbd375175c7991/src/esp8266.h
- https://github.com/sajjadiam/esp8266-at-driver/blob/82997755174247ee531813c74abbd375175c7991/src/esp8266.c
- https://github.com/sajjadiam/esp8266-at-driver/blob/82997755174247ee531813c74abbd375175c7991/src/esp8266_io.h
- https://github.com/sajjadiam/esp8266-at-driver/blob/82997755174247ee531813c74abbd375175c7991/src/esp8266_response.h
- https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md

Next: T04 prompt and payload transmission (pending owner approval of T03).
