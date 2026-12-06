# API 13 — esp8266_get_statistics review

Baseline: approved APIs 01–12, pushed to main at 0ca91200569f359e755f927a3143ff1ac782143a. API 13 is local only. Existing core is a byte-identical prefix; all prior tests and configuration/port headers are unchanged. Header changes clarify documentation only.

## Contract

- Compiled only when ESP8266_ENABLE_STATISTICS is enabled. Requires instance feature and caller-owned statistics storage. Disabled instance returns UNSUPPORTED; enabled feature with missing storage or missing port returns INVALID_STATE. NULL argument or direct source alias returns INVALID_ARG; uninitialized instance returns NOT_INITIALIZED. Rejection preserves output and state.
- Copies all retained counters and saturated flag without I/O, callbacks, reset, normalization, or mutation. All initialized lifecycle states supported. Destination must be writable and disjoint from handle and bound storage. Serialized owner only. O(1) with respect to buffer capacity. Natural ABI alignment; no layout changes.
- Getter does not establish completeness or correctness of statistics producers. No target link/run, HIL, WCET or stack measurement.

## Verification

Linux GCC and Clang, strict C11 ASan/UBSan: 158 prior API checks (including feature exclusions), 16 new checks (6 active, 10 excluded); 30 injected records per active build, 180 total, including all 34/42 uint32_t fields and both saturation flag states, repeated reads, initialized/disabled/missing storage/direct alias/rejection checks, zero callbacks. 26 default CTest executions (13 per compiler; statistics excluded by default). Six Clang freestanding minimal/full syntax checks and statistics/event symbol removal checks. Matrix ran with core compiled once per configuration and same warning/sanitizer definitions as run_tests.sh. See test-results.txt. Reproduce with ./run_tests.sh.

Next: API 14 — esp8266_reset_statistics(), after owner approval.
