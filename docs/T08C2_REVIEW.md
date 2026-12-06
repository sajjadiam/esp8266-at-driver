# ESP-03 T08C2 — Bounded pre-profile AT probe

Status: implementation and test registration; CI pending at creation. Baseline T08C1 c73d21924d354cad8aff532162fbd08f013cf9eb passed GitHub Actions run 47681469059, including the configuration/freestanding matrix.

## Design

- AT bootstrap is an internal operation, never reserves the public transaction mailbox or allocates a public transaction ID. Eligible owners: admitted clean initial attachment, controlled initial attachment after current physical boot qualification, and manual physical recovery after current boot qualification. No speculative AT in an unknown mode; software-reset execution remains deferred.
- Recheck the exact standard bootstrap command table contract before issuing the immutable four bytes AT CR LF. A fixed array avoids command scratch writes. No heap, format conversion, implicit retries or configuration mutations.
- Use the existing esp8266_io_rx/tx and strict text framer. One RX callback and at most one TX callback per call; copy/parse each bounded by max_rx and accepted TX by max_tx. RX is observed before TX; TX requires a fresh clean empty read and both nonzero budgets. Retained bytes are processed before further TX. Status-only RX still observes sticky faults. BUSY does not certify empty RX. A fresh clock follows RX and TX; after a terminal candidate, sample again before success. Fatal errors retain work counts and UART fault bits for the future executor.
- Before full TX acceptance, accept only an in-order canonical echo of the accepted command prefix; reject any premature response. After acceptance the narrow bootstrap grammar allows empty CR/LF lines, at most one exact AT echo and exact OK. Reject other lines (including ERROR, busy and ready), duplicate echo, prompt, data headers, malformed framing and overflow. This deliberately does not implement a general URC or legacy echo grammar; noncanonical echo and asynchronous notifications fail closed until qualified support is added. No scan for OK inside arbitrary bytes. Preserve trailing bytes beyond the terminal line for the next stage.
- OK only means the AT probe completed; it does not identify firmware, set READY, clear root fault, advance session generation, clear TX uncertainty, or qualify application commands. No assumption that copy-accept equals wire idle.

## Timing

Reuse physical_deadline_ms for the mutually exclusive AT TX and response guards. Arm tx_ms on entry and command_ms only after the entire command is accepted, from a fresh post-callback observation. No renewal on partial acceptance, BUSY or partial RX. next_deadline includes the guard in active PROBING/RECOVERING states. Before/after I/O reject expiry at equality; a callback crossing a deadline cannot yield probe success. Manual recovery admission deadline remains fixed. For controlled initial attach only, API03 explicitly permits a separate probe interval: after verifying the original admission deadline at probe entry, arm overall_ms once. Clean attach retains its original overall deadline. Fault containment disarms scheduler visibility.

## Tests

test_at_probe.c registers in CMake and run_tests.sh. 192 synthetic successful-sequence cases are defined (3 owners x 2 time origins x 4 TX budgets x 4 RX budgets x 2 echo modes). Tests exercise zero budgets, exact accepted prefix, early echo across partial TX, retained tail, premature OK, terminal mismatch, data prefix, malformed control byte, line overflow, callback BUSY/error/invalid geometry, sticky RX fault, deadlines at equality, wraparound and callbacks crossing deadlines. Admission and fault-containment tests verify no public ID/mailbox changes and no session commit. These counts describe authored test cases, not yet observed passing results. CI executes integrated tests; no local build, target link, WCET, stack or HIL claim.

## Compatibility and next stage

Handle layout changes: one enum, one uint8_t offset and one bool; reuse deadline storage, no new configuration macro, public function or port capability. Recompile all translation units. Size impact not measured. The internal probe result accounts copied/consumed/accepted work separately; future executor must latch fatal observations immediately. No general response classifier or dispatch before profile qualification. GMR extraction, profile qualification, session commit and process integration remain incomplete.

## References

- Espressif ESP-AT v2.3.0.0 ESP8266 Basic AT Commands (AT execute returns OK; ATE echo control): https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Basic_AT_Commands.html
- ESP-AT command-set CR/LF contract: https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html
- Existing API03/API04, T01/T02 parser and IO, T08B and T08C1 repository contracts. Canonical echo subset is a conservative implementation choice, not a claim that every supported firmware emits that exact sequence.
