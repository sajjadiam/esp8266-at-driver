# ESP-07C1 — Requirements traceability and release gates

Reviewed source baseline: 9d66552679080d9532f04bda9a3d6dfd8da336e6. CI run
[47998123572](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/47998123572)
was in progress at preparation time; GCC host passed. Previous baseline
8cc6cc5bfc3f8da4a3ab4fd9f3448a49d259a4d2 passed all jobs in
[47996897453](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/47996897453).
Do not transfer that result to later commits.

The following is a manual mapping of existing host test groups to the stable
[R01–R17 requirements](requirements.md). A named test is evidence of covered
behavior, not proof of every acceptance condition. Tests are listed by the
CTest name (source tests/host/test_<name>.c), unless another path is given.
PARTIAL means implementation/evidence exists but acceptance is open;
DEFERRED means a required part of original scope is missing. No requirement
is certified for production hardware here.

| Requirement | Existing host evidence / review | Acceptance gap | Status |
|---|---|---|---|
| R01 C11 portable core | run_tests.sh strict compiler flags, freestanding ARM/RISC-V/AVR syntax; ESP07A1_REVIEW.md, ESP07A3_REVIEW.md | target link, ARMCLANG 6, comprehensive allocation/recursion/global audit | PARTIAL |
| R02 port contract | init, io, physical_recovery, recovery_port | physical callback qualification and real electrical tests | PARTIAL |
| R03 ownership and instances | init, deinit, buffered_port, irq_port, dma_port, port_integration | MCU IRQ/DMA concurrency and multiple live hardware instances | PARTIAL |
| R04 bounded cooperative service | has_pending, next_deadline, ready_process, bootstrap_process, port_integration | measured worst service gap, WCET and interrupt nesting | PARTIAL |
| R05 parser safety | parser_text, parser_prompt, parser_decimal, parser_ipd, parser_binary, parser_passive, parser_guard, parser_dispatch, parser_partition | latest exact-checkout fuzz evidence and independent real grammar/capture | PARTIAL |
| R06 transaction and ownership | submit, cancel, take_result, transaction, send, terminal, stop, io | real TX retirement and late-response behavior | PARTIAL |
| R07 synchronization containment | ready_process, recovery_execution, boot_qualification, port_integration | actual UART loss and fresh boot boundary | PARTIAL |
| R08 bounded recovery | recover, physical_recovery, software_reset, recovery_port, port_integration | board-level reset/EN/power timing and real fault injection | PARTIAL |
| R09 profiles | at_probe, gmr, gmr_transport, profile_match, session_commit, get_firmware_info | independently captured exact firmware binary hash, GMR and supported grammar | PARTIAL |
| R10 optional build features | run_tests.sh, tools/features/feature_audit.py, tools/api/api_audit.py, tools/resources/resource_report.py | current CI result, target link/map, semantic coverage of reserved switches | PARTIAL |
| R11 lifetime and overflow | init, submit, take_result, stream_rx, buffered_port, irq_port, dma_port, ESP07A1_REVIEW.md | caller lifetime proof and hardware memory/coherency | PARTIAL |
| R12 Wi-Fi/persistence | bootstrap_process, ready_process, COMMAND_COVERAGE.md | actual firmware persistence/credential handling and reconnect | PARTIAL |
| R13 TCP client/server and UDP | bootstrap_process, stream_rx, send, COMMAND_COVERAGE.md | TCP server start/stop and inbound lifecycle absent; hardware datagram evidence absent | DEFERRED |
| R14 receive policies | parser_passive, parser_ipd, stream_rx, bootstrap_process | actual active/passive behavior, UDP loss and backpressure | PARTIAL |
| R15 custom AT containment | build_command, submit, transaction, ready_process | profile policy and full command/injection security review | PARTIAL |
| R16 diagnostics | get_statistics, reset_statistics, get_fault, get_snapshot, take_event | full credential/log redaction and optional diagnostics audit | PARTIAL |
| R17 reproducible release evidence | tools/hil/hil_check.py, tools/resources/resource_report.py, tools/api/api_audit.py, RELEASE_CHECKLIST.md | actual HIL, target resource evidence, owner release approval | PARTIAL |

## Release classification

Host-validated engineering snapshot only, conditional on exact-checkout CI.
No production release, no compatibility claim, no version tag. R13 is not
silently removed from the original requirements; a narrower release scope
requires explicit owner approval, or the missing server lifecycle must be
implemented and tested. Other catalog-only commands are documented in
COMMAND_COVERAGE.md. ARM/RISC-V/AVR syntax checks are not executable target
qualification. HIL checker coverage (14 scenarios) is not HIL execution
(0 actual scenarios recorded). Native resource reports are not target flash,
RAM or stack limits. No independent comprehensive security audit recorded.

## Evidence to retain for each future candidate

- Exact full source SHA, clean checkout and compiler versions/flags.
- Exact-checkout CI run and jobs, sanitizer results and fuzz corpus/run log.
- Native resource/API/feature JSON reports, target linked map, stack and
  timing measurement separately.
- Board/module revision, firmware image hash, qualified GMR profile,
  UART configuration, test policy and independent captures.
- Known limitations and explicit owner scope/release approval.

A source archive, if produced, must be from the reviewed full SHA, not a
moving branch; record SHA-256 separately. No tag or publication is authorized
by this preparation step.
