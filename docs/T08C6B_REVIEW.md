# T08C6B — READY transaction executor

Baseline 803ca7ad067261c276c01458cc578a2248fe6d24; CI 47762995512 completed successfully.

Integrates RX observation, parser guard, stop policy, one complete token per step, classifier, URC dispatch, command and qualified prompt/payload TX, terminal publication and fault containment. One RX callback and at most one TX callback per pass. No TX after nonempty RX in same pass. Old TX phase deadline is checked after callback even if phase advanced. Optional event allowance scoped to process and enforced at common enqueue; mailbox independent.

Exact complete echo accepted once after full command acceptance; partial echo can stall until timeout (use echo disabled for partial TX). Standard waiting information copied with CR/LF into optional response buffer, overflow fails closed; no command-specific semantic interpretation. Binary/header routing not integrated; rejects data prefix. Send path wired but not covered by new end-to-end send tests. Idle TX retirement requires independent capability; without it next submit may remain blocked. Software reset, retry/abort and auto recovery pending. Handle layout changes for echo and optional event allowance. No new public signature or macro. No heap, HIL or measured WCET.

Tests: 128 standard command sequences (8 TX x 4 RX x 2 outcomes x 2 clock origins), full echo after acceptance, response storage, URC, zero budgets, fault, timeout before/after TX, cancellation, overflow, data header rejection, premature response and preservation of pending result. Registered in CMake/run_tests.sh. New CI not yet verified. References: existing T01–T07 contracts, API submit/take_result/process, T08C6A.
