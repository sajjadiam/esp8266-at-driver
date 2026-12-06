# ESP-02 P05 — Known-length binary consumption

Baseline: approved P04, main commit 610eaa150e0e2c0852bbfd4070845f374788a5e6. P05 is local pending owner approval.

## Contract

`esp8266_parser_binary_commit(parser, available)` is a content-independent accounting primitive. Caller must first bound the offered payload to frame_remaining, route only that prefix, and commit only the accepted (or explicitly discarded) bytes. The function itself clamps consumption to min(available, frame_remaining); it never reads memory, copies bytes, invokes a callback or mutates retained chunk indices. A zero offer makes no progress. On final commit it clears frame_length, frame_remaining, frame_deadline_ms and frame_deadline_valid and restores TEXT; FRAME_END must be dispatched before feeding trailing bytes. Frame metadata and original length needed at completion must be retained by the caller before commit. A zero-length header already returns TEXT in P04; caller handles completion and deadline clearing without invoking this primitive. Rejected calls do not mutate context. Compare size_t and uint32_t before narrowing: if available exceeds remaining, remaining necessarily fits size_t; otherwise available fits uint32_t.

`esp8266_parser_binary_discard` selects irreversible discard for an established nonempty frame; repeated selection is idempotent and preserves the deadline and remaining count. Caller records data loss and invalidates affected connection as required. Discard does not recover an unknown boundary or bypass a timeout. No transport routing, UDP atomic publication, RX callback, UART or deadline enforcement is implemented; P07/P08 own fault, timer and dispatcher integration. No new layout, configuration switch or public API. Existing production files other than internal parser source/header and existing tests are unchanged.

## Verification

Reproduce `./run_p05_review.sh`. Actual GCC/Clang strict C11 ASan/UBSan default/minimal/full: six P05 targeted executions, each 84 count combinations, 30 invalid-context geometries and 514 stream split cases. All 24 targeted P01–P04 regressions passed. Default CTest: 42/42 across both compilers. Independent header syntax: 10/10; freestanding AVR/Cortex-M0+/RV32IMAC minimal/full syntax: six checks. The split tests exercise accounting through a synthetic IPD header and subsequent OK line, with all 256 octet values in the synthetic payload; the primitive never reads the payload, so this is not a delivery-integrity or real UART test. No full optional matrix rerun locally, target linking, WCET, stack measurements or HIL. See test-results.txt.

Reference: approved P04 grammar contract (P04_REVIEW.md), ESP8266 ESP-AT v2.3 TCP/IP commands https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html; DRV8701 coding guidelines https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md.

Next: P06 passive receive grammar.
