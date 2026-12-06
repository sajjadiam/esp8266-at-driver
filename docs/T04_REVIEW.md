# ESP-03 T04 — Qualified prompt and payload transmission

Status: local review only; not pushed. Baseline approved T03 commit
`ebcd77cceb9ecd75d79b6561a90fc690073d0cc8` (GitHub Actions success verified).

## Scope

- Extend private `esp8266_transaction.c/.h` for admitted normal-mode TCP/TLS
  CIPSEND transactions, preliminary OK, one-shot prompt permission, bounded
  BORROWED/COPY/STREAM payload execution and final response candidates.
- Register `tests/host/test_send.c` in CMake and run_tests.sh. No change to public
  headers, port, configuration, admission, parser, classifier or previous tests.
- T04 send-specific functions are compiled only when TCP or TLS is selected.
  The existing command step rejects send completion in a no-TCP/TLS build.
- Historical review reports and logs retain their own scope; they are not T04
  test reruns. This archive is not a release or a production-ready driver.

## Reference and qualification

ESP-AT ESP8266 v2.3.0.0, TCP/IP AT Commands, AT+CIPSEND Set Command:
https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html#at-cipsend-send-data-in-the-normal-transmission-mode-or-wi-fi-passthrough-mode
The documented normal-mode sequence is preliminary OK, prompt, exactly the
specified number of serial octets, then a send result; ERROR may occur on a
broken connection. The documented ESP8266 maximum is 2048 bytes for this form;
production uses the admitted qualified profile limit, not a new hardcoded limit.
The runtime profile and staged command are immutable during execution. Actual
firmware profile qualification and physical captures remain future work.
No UDP sends, passthrough, CIPSENDEX or unknown/custom grammar are enabled.

## Contract

COMMAND_TX -> WAIT_RESPONSE -> WAIT_PROMPT -> PAYLOAD_TX -> WAIT_SEND_RESULT.
The shared command step accepts PROMPT_SEND only after revalidating the target.
The standard response function still accepts OK_ERROR only. A preliminary OK
moves a send into WAIT_PROMPT; it is not success. Prompt permission is computed
from current state and a clean token boundary. Consume only a fresh authorized
PROMPT and immediately revoke permission by changing phase. A repeated prompt
is not authorized. Before every step, the serialized executor must observe RX
faults, dispatch intervening URCs and pass fresh time. After each callback it
must recheck faults and time before further protocol work.

Revalidate the captured session/generation/link ID, OPEN state, loss latch,
connection table, multiplexing mode, selected transport/role, firmware known and
supported capability masks and payload ownership. Duplicate open records are
rejected. Target validation scans the caller-owned connection table: O(C) per
qualification, not O(1). Admission already establishes staged command length,
rule and exact payload length; the owner must not mutate private state or the
profile/configuration. Firmware has no host generation tags; this is not proof
against an unobserved remote close/reopen race.

The payload offer is bounded by the remaining payload, caller TX budget and
network max_tx_chunk_size. STREAM production is additionally bounded by staging
capacity. A production-only step returns PENDING with zero accepted bytes; a
later scheduler step offers the retained chunk. It counts as work, not a TX
byte or a terminal result. A partially accepted chunk is retained and never
regenerated. BUSY retains counters, zero budget invokes no callback. Provider
OK/0, nonzero written on error, descriptor mutation, overproduction, PENDING,
invalid status and NO_DATA (ambiguous with scheduler no-work) map to ERROR_PORT.
Other provider errors propagate. At most one provider or UART write callback
per payload step. No heap, new persistent state, manual packing or public API.
The provider must obey memory bounds and no-reentry; the driver can detect a
bad reported count but cannot undo an out-of-bounds write in an arbitrary callback.

Phase intervals are response, prompt, TX and send-result timeouts in sequence;
the admission-wide deadline never extends. RX retained/incomplete framing defers
payload TX; this is deliberately conservative and can starve TX until timeout.
Accepted bytes on valid UART ERROR still count, without a phase advance.
SEND OK only in WAIT_SEND_RESULT with full acceptance is a success candidate.
SEND FAIL or ERROR in that phase yields ERROR_SEND_FAILED/FAILED. Preliminary
ERROR/qualified FAIL yields firmware failure; ambiguous post-OK or partial-TX
responses remain protocol errors with UNKNOWN outcome. A matching qualified
CLOSED yields CONNECTION_LOST. A reset notification yields SYNC_LOST. Other URCs
must be applied by the future executor; information lines (including Recv N
bytes) are not interpreted as confirmation. No candidate clears wire exposure,
quiescence, publishes the terminal mailbox or asserts remote delivery. Do not
send new AT text after a post-prompt fault, and do not retry failed steps.

## Verification

Reproduce: `./run_t04_review.sh`. Strict ISO C11, GCC 14.2 and Clang 17,
-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wundef -Werror,
ASan/UBSan with no recovery. Default, minimal and full targeted builds: T03
6/6, T04 four active passes plus two intentional exclusions (no public
admission/TCP/TLS). TLS-only, Copy-only and Stream-only: six additional active
T04 runs. In total ten active T04 runs and two excluded runs. Each active
ownership mode runs 20 budget/acceptance combinations (5 x 4): 18 ownership-mode
runs across ten active builds, 360 combinations in total. Tests call real
Submit, TX, P08 dispatcher and T02 classifier for preliminary OK/prompt; verify
byte-exact binary output including NUL, prompt, CR/LF and 0xff; check stale
identity, duplicate records, capability loss, cancellation, wrap-around,
retained RX, BUSY, UART error and invalid provider reports. Final send-result
candidates are tested directly, not through a real UART transcript.
58/58 default CTest executions across both compilers (29 each); independent
header syntax checks for all local src headers; six freestanding syntax checks
for transaction.c (AVR, Cortex-M0+, RV32IMAC, minimal/full).
Initial fixture with one-byte-short command length was rejected by Submit;
fixture corrected, no production workaround. Results in test-results.txt.

## Limitations

No public process executor, terminal publication, URC state update, response
storage, automatic fault latch/recovery, confirmed byte count, HIL, target
linking, WCET/stack measurement or full optional configuration matrix rerun.
READY and profile are synthetic test fixtures. Future executor must arbitrate
terminal candidates exactly once and establish a trusted command boundary.
No new tag or release. T04 is held for owner review.
