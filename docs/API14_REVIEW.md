# API 14 — esp8266_reset_statistics review

Baseline: approved API 13, pushed to main at adf9878be9035d6de8112a3723c5ebfda5132696; remote CI completed successfully. API 14 remains local pending owner approval.

## Contract

- Compiled only with ESP8266_ENABLE_STATISTICS. NULL handle returns INVALID_ARG, uninitialized returns NOT_INITIALIZED, missing binding/storage returns INVALID_STATE, disabled instance returns UNSUPPORTED. Rejection preserves state and statistics.
- Typed zero initialization clears all counter and maximum fields and saturated flag in caller-owned storage. No I/O, callbacks or other state mutation. All initialized lifecycle states permitted, including active transactions. Serialized owner only; never ISR or callback. Reset is not an accounting epoch: a transaction admitted before reset can complete afterward.
- No layout/config/port changes. Previous core is a byte-identical prefix, and all 13 prior tests are byte-identical. Header changes document contract only. No HIL, target linking, WCET or stack measurement.

## Verification

GCC and Clang, strict C11 ASan/UBSan: all 14 test programs in eight configurations per compiler (224 executions including feature-excluded checks). 208 regression checks; 16 API 14 checks (6 active, 10 excluded); 30 injected records per active build, 180 total; repeated reset, semantic comparison of all 34/42 fields, getter verification, handle byte preservation and zero callbacks. 28 default CTest executions (statistics excluded by default). Six freestanding syntax checks and statistics getter/reset symbol checks. Core compiled once per configuration; see test-results.txt. The updated run_tests.sh includes reset in the six base configurations and two dedicated statistics configurations; the actual review ran all tests in all eight instead of only the relevant tests in supplemental builds. Prior supplemental event/submit/snapshot-only configurations were not rerun this increment. No claim of real firmware execution.
