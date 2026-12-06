# ESP-02 P01 — Incremental text framing review

Baseline: approved API 01–16 at main commit caa9a8d675d12ecc9ea660e778fc88a381828e63 (remote CI success). P01 is local, awaiting approval. No new public API or macro.

## Implementation

`src/esp8266_parser.c` and its private-by-contract header implement a one-octet text-framer primitive, not a UART executor. It uses caller-owned line storage and the existing parser context. `cr_pending` is a new mandatory field; strict CR/LF boundaries, nonempty lines, no NUL terminator, full usable buffer capacity. Empty lines are skipped. Tabs and bytes >= 0x80 are retained as opaque text; other control bytes (except framing CR/LF) and DEL are rejected. Leading '>' is rejected until P02. Other occurrences of '>' are text. Text overflow or invalid framing enters sticky LOST. There is no heuristic scan for OK or ready and no implicit reset.

At the exact initial prefixes `+IPD` or `+CIPRECVDATA`, the text step returns HEADER, preserves prefix bytes, and stops before consuming the delimiter. This conservatively includes passive notifications and malformed suffixes. The caller must not advance retained RX on BLOCKED or INVALID_ARG. Other results consume exactly one octet. LINE view is borrowed from line workspace, and must be dispatched before reuse. No header length decoding or payload processing exists yet. The guard remains compiled even without network support. Only a qualified normal-mode text grammar with no other data-bearing reports is permitted; unknown grammar, boot output, passthrough, and other data-bearing reports such as MQTT are not supported. The documented ESP-AT response/report list is not proof of a universal CR/LF-only grammar. Strict CR/LF and control-byte policy require versioned transcript qualification, including echo behavior.

`esp8266_recovery_boundary_valid()` now rejects partial CR even when line_length is zero, affecting both Software Reset admission and raw submit admission. The corresponding tests are extended. All other API implementations and existing tests are unchanged except a source file description. Build files include the new module. Natural alignment, all translation units rebuilt with the same configuration. No manual padding. Existing state layout changes due to `cr_pending`; no stable ABI promise.

The framer uses constant bounded work per byte (at most fixed 4/12-byte prefix comparisons at those lengths), hence O(N) total; it does not allocate or call a port. Lifecycle, synchronization, fault publication, counters, RX loss and timers are NOT updated here; the future executor must act on the result, stop when LOST or HEADER and maintain byte/transition budgets. The current scheduler cannot yet run the parser. No frame timeouts or prompt recognition in P01. Do not deploy as a complete driver.

## Verification

Run `./run_p01_review.sh` to reproduce the actual targeted verification, or `./run_tests.sh` for the larger optional matrix (not rerun this increment). GCC 14.2.0 and Clang 17 strict C11 with ASan/UBSan, nonrecovering errors. Six active P01 runs, six recovery regressions, four active submit regressions plus two feature-excluded submit builds. Each P01 run checks all 256 chunk partitions of a nine-byte transcript (the test feeds one octet at a time; it does not exercise a real UART or chunk reader), 32 capacities, 512 text octet/CR suffix cases, both prefix guards and all 256 octets blocked in each non-TEXT state, malformed framing, exact lengths, canaries, disjoint instances and invalid descriptors. Default CMake/CTest 17 tests per compiler (34 total, including optional-feature-excluded programs); five independent headers per compiler; six minimal/full freestanding syntax checks on AVR, Cortex-M0+ and RV32IMAC. No target linking, stack/WCET or HIL. See test-results.txt for actual output.

References:
- https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html
- https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
- https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/AT_Command_Set_Comparison.html
- https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md

Next: P02 prompt recognition with transaction context, then bounded decimal decoding and profile-qualified data headers.
