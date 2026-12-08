# ESP-08B4 — Requirements traceability and release gates

Reviewed source baseline 71b6e9bfc5d8089ba2632911b8ca3b144658f5ac. Last confirmed all-job success at preparation:
[CI #98](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48023196513),
revision 85db97a16fb2c3ef00ae737d153d03948881d803. CI #99 was in progress
at preparation. The deinit retention correction in this increment needs
exact-checkout CI. Prior [ESP-07 traceability](ESP07C1_TRACEABILITY.md)
remains a historical record. Stable R01–R17 requirements are unchanged.

PARTIAL means host implementation/evidence exists but acceptance remains open.
No production hardware requirement is certified.

| Requirement | Existing host evidence / review | Acceptance gap | Status |
|---|---|---|---|
| R01 C11 portable core | run_tests.sh strict compiler flags, freestanding ARM/RISC-V/AVR syntax; ESP07A1_REVIEW.md, ESP07A3_REVIEW.md | target link, ARMCLANG 6, comprehensive allocation/recursion/global audit | PARTIAL |
| R02 port contract | init, io, physical_recovery, recovery_port | physical callback qualification and real electrical tests | PARTIAL |
| R03 ownership and instances | init, deinit, buffered_port, irq_port, dma_port, port_integration | MCU IRQ/DMA concurrency and multiple live hardware instances | PARTIAL |
| R04 bounded cooperative service | prior ESP-07 evidence; server_deadline, server_executor, bootstrap_process | physical worst service gap and WCET | PARTIAL |
| R05 parser safety | parser_text, parser_prompt, parser_decimal, parser_ipd, parser_binary, parser_passive, parser_guard, parser_dispatch, parser_partition | latest exact-checkout fuzz evidence and independent real grammar/capture | PARTIAL |
| R06 transaction and ownership | prior ESP-07 evidence; server_state, server_executor, public parent ID and independent result tests | real TX retirement, late response, hardware behavior | PARTIAL |
| R07 synchronization containment | prior ESP-07 evidence; server_executor, server_links, bootstrap_process recovery | actual loss and fresh boot boundary | PARTIAL |
| R08 bounded recovery | recover, physical_recovery, software_reset, recovery_port, port_integration | board-level reset/EN/power timing and real fault injection | PARTIAL |
| R09 profiles | prior ESP-07 evidence; server_plan, typed bootstrap fixture, profile rules | exact binary hash, GMR, actual firmware grammar | PARTIAL |
| R10 optional build features | run_tests.sh server linear/ring/typed matrix, nm checks, feature audit, resource report | target map and remaining feature scope | PARTIAL |
| R11 lifetime and overflow | prior ESP-07 evidence; server_links, server_executor, bootstrap_process; new deinit parent retention regression (CI pending) | hardware memory/coherency and caller lifetimes | PARTIAL |
| R12 Wi-Fi/persistence | bootstrap_process, ready_process, COMMAND_COVERAGE.md | actual firmware persistence/credential handling and reconnect | PARTIAL |
| R13 TCP client/server and UDP | server_plan, server_state, server_links, server_executor, bootstrap_process, stream_rx, send; COMMAND_COVERAGE.md | exclusive normal-mode TCP server only; physical server/client/UDP lifecycle, throughput and loss evidence | PARTIAL |
| R14 receive policies | prior ESP-07 evidence; server_links and public linear/ring active RX cases | actual active/passive RX, UDP loss and backpressure; passive server RX not claimed | PARTIAL |
| R15 custom AT containment | build_command, submit, transaction, ready_process | profile policy and full command/injection security review | PARTIAL |
| R16 diagnostics | get_statistics, reset_statistics, get_fault, get_snapshot, take_event | full credential/log redaction and optional diagnostics audit | PARTIAL |
| R17 reproducible release evidence | tools/hil/hil_check.py, tools/resources/resource_report.py, tools/api/api_audit.py, RELEASE_CHECKLIST.md | actual HIL, target resource evidence, owner release approval | PARTIAL |

## Subsequent evidence (ESP-08B5)

The deinit correction was pushed as c984870240a393e6cce34bb5652b7cec511bb042.
[CI #100](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48025905634)
completed successfully in all three jobs. See [final host regression evidence](ESP08B5_REGRESSION.md).
The R11 regression is now host-verified on that exact revision. Hardware
acceptance remains open; no requirement status is promoted to PASS.

## Server review

- Parent/child IDs share a monotonic allocator; zero is exhaustion, never
  a valid ID. The private child result is not a public transaction result.
- Query absence, limit, start and timeout require correlated evidence;
  ambiguous operations do not authorize replay. STOP preserves accepted links.
- Accepted links require session/generation, qualified active RX and
  matching ownership. Closed records may be reused only after RX is drained.
- Separate terminal mailbox survives recovery. Review found deinit could
  discard an unread parent result despite the existing unread-result
  contract. Add a deinit-local guard, not a global busy guard (recovery must
  remain possible); regression covers active, canceled, successful start,
  stop and fault cases. No new handle fields.
- ESP-AT 2.3 ESP8266 documentation confirms multi-link prerequisite,
  limit-before-start and graceful deletion with parameter 0. No automatic
  firmware compatibility inference. [Pinned vendor reference](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html).

## Release classification

Host engineering baseline, not a production release. R13 moves from
DEFERRED to PARTIAL, not PASS. CI #98 confirms matched native resource
delta and independent feature configurations, not target linked memory or
WCET. No HIL or independent comprehensive security audit. Exact firmware
identity and board captures, target resource/timing evidence, security
review and owner release approval remain gates. No tag or version
publication. See [checklist](RELEASE_CHECKLIST.md) and [server guide](TCP_SERVER_GUIDE.md).
