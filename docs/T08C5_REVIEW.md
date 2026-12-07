# ESP-03 T08C5 — Owner-serialized session commit

Baseline: 4f2282261a64585474f73678776cdde7aca80b11. T08C4 host GCC and Clang jobs passed at first observation; matrix was still running.

## Final gate

esp8266_bootstrap_commit_step recomputes the exact registry match, checks the next session generation without wrap, checks the admission deadline before matching, after matching and after RX, and performs at most one RX callback with capacity at most one byte. Zero budget observes status/faults only, never certifies empty RX. BUSY is not evidence. Any retained tail or unexpected new byte rejects commit, without discarding the byte to achieve READY. UART errors/faults propagate with work counts. This conservative policy can reject valid asynchronous notifications; full pre-qualification URC handling is deferred. RX observations and parser changes on failure are not rolled back; the executor must contain fatal errors immediately. Unsupported/configuration failures must be mapped by the executor to a valid causal fault status. No TX or assumption of wire idle.

## Publication

All fallible validation precedes publication. With serialized owner access, final fresh clock sample is the logical commit point; no ISR/thread atomicity or hardware atomicity is claimed. Publish selected immutable profile, observed GMR identity and only three independently observed capability bits. Increment session_id once (UINT32_MAX is usable as the last generation); disarm start/recovery/retry deadlines, release GMR workspace ownership without erasing bytes, reset parser to empty TEXT and network/Wi-Fi observations to UNKNOWN. Retire old connection record identities and logical buffered counts, restore configured initial RX policies; caller payload memory is not erased, but old buffered bytes are no longer available as live connection data. Preserve statistics, public transaction sequence/mailbox and queued historical events. Clear the active fault latch but retain valid historical root record, reset last_error to OK, preserve TX uncertainty until independently proven retired. Publish READY and synchronized before optional state notification; notification cannot veto commit.

## Tests and limits

test_session_commit.c registers in CMake and run_tests.sh. Twelve owner/clock/generation combinations (3 x 2 x 2; initial-owner generation variants intentionally identical), zero budget/BUSY, exact-once commit, session exhaustion, mismatch, deadline equality, post-match and post-RX expiry, retained tail, newly copied byte, sticky fault, UART error and optional network retirement. These are authored scenarios, not confirmed passes until CI completes. No new persistent fields, config macros, port capability or public API. Time cost bounded by configured registry, rules, identity and connection capacities: O(NL+R+C); at most three clock calls, one RX callback and zero TX callbacks; optional state event/log notification follows publication. No measured WCET or target stack/HIL evidence. A clean RX read is an observation, not a guarantee of no later traffic; later asynchronous faults must be observed by executor. No real built-in firmware descriptor is supplied. Optional runtime capabilities and network modes remain unknown. No public process integration, software reset executor or retry policy here.

References: repository API03/API04, get_fault/get_snapshot contracts in esp8266.h; T08C4_REVIEW.md; existing esp8266_io_rx and state notification primitives.

Next: T08C6 integrate recovery/start/process execution, bounded accounting, fatal fault mapping and post-commit service.
