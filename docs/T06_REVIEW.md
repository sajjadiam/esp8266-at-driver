# ESP-03 T06 — READY-session URC dispatch

Status: local review only; not pushed. Approved T05 baseline:
`7911024007cc546543617511a6c217dd50f58371`, GitHub Actions success verified.

## Scope and design

- Add internal `esp8266_urc_dispatch()` in `src/esp8266.c`, declared in the new
  `src/esp8266_urc.h`. Reuse the common terminal invalidation and state notification
  helpers; factor the existing state and terminal event producers into one private
  enqueue primitive. The established initialized storage/non-reentry contract
  remains unchanged. No public API, macro, persistent state or handle layout change.
- Consume fresh complete classified LINE tokens only in a live, qualified READY
  session. Return OK for handled reports, NO_DATA for tokens requiring command
  policy, CONNECTION_LOST for an affected public send, SYNC_LOST for unexpected
  readiness/restart, PROTOCOL for malformed classified reports. The caller must
  resolve failures before further TX. The routine neither publishes a terminal
  result nor starts recovery; it must not be used during bootstrap or recovery.
- With station observation compiled and enabled, record association, IPv4-ready
  and disconnect separately. Duplicate equal state observations do not emit
  additional station hints. IPv6 LL/GL reports are consumed without asserting
  IPv4 readiness; no IPv6-specific observation fields/events exist yet. A contradictory
  observed Station report invalidates a previously disabled/SoftAP-only mode,
  rather than inferring a new configured operating mode.
- Disconnect invalidates the enabled network table even if station observation is
  disabled. A new association after GOT_IP or contradictory mode also invalidates
  the table. Preserve SoftAP state and individual socket records: the record
  format does not identify a socket's interface. This is intentionally conservative
  and can stop a send on an unaffected AP-side socket until requalification.
- CLOSED with exactly one assigned current-session identity in a trusted table
  transitions that record to CLOSED, invalidates the reported pending-count validity,
  and preserves the generation, remote metadata, host-buffered RX, offsets and
  storage. The old pending value is diagnostic, not a live count; no guarantee
  of reading any module-buffered bytes after close is made. Duplicate CLOSED does
  not emit a duplicate close event. Historical session records do not match.
- CONNECT, untracked/ambiguous CLOSED, unknown mode or inconsistent link limit
  invalidate the table; do not allocate a new generation or claim a connection
  OPEN. Closing the active send target or invalidating the table returns
  CONNECTION_LOST. A different known closed link does not itself fail a send.
- Unexpected ready/restart invalidates synchronization and framing, resets observed
  Wi-Fi/network mode knowledge, and preserves the old session ID for diagnostics
  and active terminal publication, retained host records, historical firmware info,
  root fault and TX quiescence. READY notification is a module observation, not
  evidence of successful driver recovery; do not synthesize MODULE_RESET from a
  token that does not independently prove a reset. Executor must resolve any active
  transaction with an appropriate uncertain completion and discard untrusted RX.
- Event enqueue remains drop-new, saturating count, sticky loss; authoritative
  state changes do not depend on available queue space. Optional state log callback
  may run on unexpected readiness/restart; no port or clock callbacks are added.

## Reference

ESP-AT ESP8266 v2.3.0.0, AT Messages:
https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html#at-messages
Defines station-specific association/disconnect, IPv4 and IPv6 reports, link ID
CONNECT/CLOSED and firmware readiness/restart warning. Conservative invalidation
and identity retention are host-driver policy, not firmware guarantees.
Coding conventions: https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md

## Verification

Run `./run_t06_review.sh`. Final complete execution in `test-results.txt`:
- GCC 14.2 and Clang 17 strict C11 with ASan/UBSan: 12 active targeted URC runs
  (default, minimal, full, TCP without Wi-Fi, UDP-only, TLS-only x two compilers).
  Nine context rejection cases per run; network-compiled tests additionally cover
  untracked/invalid/duplicate/unknown links, old session records, duplicate close,
  snapshot open count, optional event saturation and runtime-disabled observation.
- Six terminal, six start and six recover regressions; two active take_event
  regressions (full), four excluded. Real parser/classifier chain with trailing OK;
  synthetic active send and restart-to-terminal/take-result chains. Fixtures model
  a qualified READY session, not a completed real bootstrap.
- 62/62 default CTest executions (31 per compiler), 16 independent header checks,
  six freestanding syntax checks (AVR, Cortex-M0+, RV32IMAC minimal/full).
- Initial default targeted test succeeded; streaming tool invocation was
  unavailable, so the review script was run synchronously. Final expanded run
  completed successfully. Full six-mode regression matrix not rerun locally.

## Limits and review decisions

O(C) bounded connection lookup; other operations O(1). Queue enqueue refactor
may change stack/compiler codegen; not measured. No interface identification,
connection allocation, server admission, pending-data dispatch, IPv6 address storage,
SoftAP client URCs, detailed LINK_CONN, recovery or public process executor. Unknown
mode may classify link text as INFORMATION in T02; executor must not treat it as
proof of connection identity. A current host identity cannot detect unobserved
firmware close/reopen. No actual UART, HIL, target linking, WCET/stack measurement.
No code outside esp8266.c and the new internal header was modified; previous tests
are byte-identical. New test and build registration only. No push until approval.
