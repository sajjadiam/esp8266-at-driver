# ESP-03 T05 — Common terminal result publication

Status: local review only; not pushed. Approved T04 baseline:
`a31c5c0f797f0527f323b758e3cd397959d70dee`, GitHub Actions success verified.

## Scope and design

- Add internal `esp8266_transaction_publish()` in `src/esp8266.c` (the location of
  the existing cancellation diagnostics); declare it in `src/esp8266_transaction.h`.
  No public API or public handle layout changes. Existing immediate cancellation
  calls the common publisher instead of a separate implementation.
- Require reserved mailbox, nonzero request/admission session IDs, active phase,
  bounded stored response length, and coherent status/outcome. Reject duplicate
  publication, BUSY, NO_DATA and PENDING. Known outcomes additionally require a
  live trusted qualified profile/session, completed command admission, appropriate
  phase, clean token boundary and unexpired phase and overall deadlines. The
  candidate must be fresh, synchronous and qualified by T03/T04 or the executor;
  the publisher does not establish wire provenance independently.
- NOT_EXECUTED is limited to provably unexposed initial cancellation or expiry;
  cancellation retains its existing precedence over unobserved deadlines.
- Capture accepted payload bytes, stored response length, admission identity,
  terminal observation timestamp and pre-terminal phase. Confirmed payload bytes
  are valid only for a qualified successful exact-length normal-mode send.
- UNKNOWN or SEND_FAILED invalidates synchronization and parser framing, and
  invalidates the optional network table. READY becomes UNSYNCHRONIZED; a pre-existing
  FAULT or other non-READY lifecycle is not overwritten. No root fault or last_error
  overwrite, no new fault latch, no reset, retry or automatic recovery in T05.
- Never clear tx_quiescence_required in the publisher. Completion and retirement
  of old backend TX are distinct. A minimal port without query_tx_idle may still
  require an additional proven retirement mechanism in a future increment.
- Release all transaction descriptors and deadlines with typed zero initialization
  and TERMINAL state; set mailbox PENDING before optional notifications. No caller
  buffer bytes are erased. A full event queue drops hints and cannot suppress the
  result. State-change notification follows completion notification when needed.
- Saturating statistics count completed, succeeded, conclusive failed, unknown
  outcomes, canceled, timeouts, firmware errors and maximum duration. Canceled
  is not counted as failed; status categories and outcome categories are independent.
- The current response-storage count is captured; response collection, truncation
  detection, firmware numeric error extraction and new socket identity publication
  are outside this increment. Their result validity fields remain false.

## Reference

ESP-AT ESP8266 v2.3.0.0, AT Messages:
https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html#at-messages
SEND OK indicates submission to the protocol stack, not delivery to the opposite
end. The exact normal-mode send length is already admitted and qualified in T04.
Coding conventions: https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md

## Verification

Run `./run_t05_review.sh` from this package. Final complete execution is recorded
in `test-results.txt`. GCC 14.2 and Clang 17 strict C11 with ASan/UBSan:
- Six active T05 targeted tests (default/minimal/full x two compilers), each with
  18 rejection cases, 8 completion paths in minimal or 9 when TCP/TLS compiled,
  duplicate publication rejection, buffer preservation and optional diagnostics.
- Six cancellation and six take_result targeted regression runs; six transaction
  regressions, four active send regressions plus two excluded minimal builds.
- Four active targeted Submit -> TX -> Parser -> Classifier -> Publish -> Take
  chains, including timeout after partial command, take, backend idle evidence,
  and rejection of the next Submit despite TX quiescence. Two additional default
  CTest executions repeat the chain. Synthetic READY and fake backend only.
- 60/60 CTest executions (30 each compiler), 14 independent header checks,
  six freestanding syntax checks (AVR, Cortex-M0+, RV32IMAC minimal/full).
- Full six-mode optional configuration matrix was not rerun locally, no real UART,
  HIL, target linking, WCET or stack measurement. No public process executor yet.
  Earlier review reports and test logs are historical evidence only.

## Change set

`src/esp8266.c`, `src/esp8266_transaction.h`, `tests/host/test_terminal.c`,
`tests/host/test_transaction.c`, `tests/host/test_send.c`, `CMakeLists.txt`,
`run_tests.sh`. Reproducible local runner `run_t05_review.sh`.
`esp8266.h`, `esp8266_config.h`, `esp8266_port.h`, parser, I/O, classifier,
transaction execution source and remaining previous tests are unchanged.
Next: T06 URC dispatch, then T07 cancellation/late response and T08 fault/recovery.
