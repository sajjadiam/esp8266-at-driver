# ESP-03 T08B — Physical control and RX epoch retirement (reconstruction review)

Status: detached review candidate only; not approved or integrated on main. Baseline T08A main: 0997125f04777deedb7b0ef4fd16b030e66eab01. Original T08B archive unavailable. The reconstruction uses the documented T08B contract, not the original byte-identical implementation.

## Changes

- New optional ESP8266_HW_RX_RETIREMENT bit 9 (hardware mask 0x3ff) and retire_rx callback. Physical recovery requires TX quiescence and RX retirement. UART-only clean attachment remains unaffected.
- Physical phases: IDLE, ARM_HOLD, HOLD, RETIRE_RX, RELEASE, ARM_SETTLE, SETTLE, DONE, CONTROL_UNKNOWN. Hold and settle guards start from fresh caller-supplied clock observations after control confirmation. At most one backend callback per step; no clock callback or dynamic allocation.
- RX retirement OK guarantees old RX cannot subsequently arrive and new RX can be captured before release. It is not a boot or normal-command-mode proof. DONE does not synchronize, commit a session or replay commands.
- Held/uncertain actuator phases block subsequent recover admission. Caller must contain fatal errors immediately. No implicit release or fallback. Recompile all translation units because port and handle layout changed.
- RESET/ENABLE successful release enters DONE and returns PENDING, followed by OK on the next step. POWER_CYCLE returns OK after its settling guard. No new public API or configuration macro.

## Validation

The reconstructed physical-step C source and test ran in a reduced adapter under GCC 14.2 and Clang 17, O0/O2, strict C11 and ASan/UBSan. Four runs passed: 48 sequences, 40 guard scenarios and NULL rejection per build. These are isolated results, not integrated build results. Repeated successfully in this review turn. Six of twelve reconstructed blobs match historical T08B SHA-1 values exactly (four prior test fixtures and two build files). The remaining six require fresh integrated validation. Original reported T08B tests do not establish correctness of the reconstructed version.

Full checkout in the local compiler environment is blocked by DNS/network access to GitHub. No actual integrated CMake/CTest, full configuration regression, target link, memory-size measurement, WCET, stack measurement, HIL or new CI run has been completed for this candidate. Run ./run_t08b_review.sh and ./run_tests.sh on an actual checkout, and review results before moving main. The existing GitHub workflow is push/pull_request only; no branch or ref update was performed to trigger it.

T08C is still required: boot boundary, normal command-mode evidence before AT, AT/GMR, firmware qualification, session commit, and executor fault/deadline integration. Software reset and retry/automatic recovery remain outside this primitive.
