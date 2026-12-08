# ESP-08A6B — Public server API contract

Baseline 27d047ca8a79e03a9f01f344ee4b757124dad493. Add macro-gated public start, stop, cancel, take_result and
get_state entry points. All five check the runtime feature opt-in; init still
rejects that feature until the next qualification increment. Admission only
returns the reserved parent ID on PENDING. Public cancel normalizes immediate
local acceptance to PENDING, with final certainty retained in the parent
mailbox. Public state is a local phase snapshot, not an AT query or proof of
remote absence. IDLE denotes no owned server in this session. UNKNOWN on
lost synchronization; historical result remains independent.

Tests exercise runtime exclusion, output preservation, null and timeout
rejection, parent identity, cancellation, separate result consumption,
successful start/stop, unread-result exclusion and socket preservation.
The enabled path uses the existing synthetic READY fixture with explicit
test-only feature bit injection; public init/runtime activation and production
firmware qualification remain subsequent work. No new handle storage.
No claim of CI or HIL success for this increment.
