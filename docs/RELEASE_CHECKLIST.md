# Release checklist

Status: pre-release engineering baseline. See [requirements traceability](ESP08B4_TRACEABILITY.md)
for R01–R17 and the evidence gaps. This checklist is deliberately fail-closed:
host success does not close hardware gates, and a previous commit's CI does
not certify a new commit.

- [x] Owner approves ESP-00 architecture and baseline decisions (2026-12-05).
- [x] Map all 17 original requirements to available host test groups and open gaps.
- [x] Document implemented and deferred command scope, including TCP server.
- [ ] Exact candidate SHA: all GCC/Clang and configuration jobs successful.
- [ ] Exact candidate parser fuzz run retained; distinguish historical campaigns.
- [ ] API/link and feature consistency checks, resource inventory and example compile pass on exact candidate.
- [ ] Verify all original required functionality or obtain explicit narrower scope approval (R13 TCP server host implementation exists; physical acceptance open).
- [ ] ARM Cortex-M target link and ARMCLANG 6 evidence or explicit approved exception; syntax smoke alone insufficient.
- [ ] Exact firmware artifact hash, GMR identity, hardware configuration and qualified profile recorded.
- [ ] Real HIL integrity, stress, network disconnect, reset, UART error and recovery evidence.
- [ ] Target linked Flash/RAM, stack, throughput, CPU, service latency measured; native reports separate.
- [ ] Complete security review: input bounds, credentials, command injection, persistence and no replay.
- [ ] Verify all documentation and examples against the exact candidate.
- [ ] Explicit owner release approval, source archive checksum and version/tag decision.

P4-02 handoff: the selected core candidate is `9261ee34d175314ad2972d6a3d6ef17b07ae03dd`.
See [hardware handoff](HARDWARE_HANDOFF.md) for candidate workflow links,
known hardware blocker and ordered test plan. Candidate CI was still
running at documentation freeze; verify the exact checkout before
qualification. No hardware or release gates are closed here.

Historical confirmed host baseline: c984870240a393e6cce34bb5652b7cec511bb042
([CI #100](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48025905634)).
See [exact-checkout evidence](ESP08B5_REGRESSION.md). The candidate-specific
checkboxes remain open until a final candidate is selected and its own CI
verified; this evidence commit does not certify itself.
Earlier fully passed baseline: 8cc6cc5bfc3f8da4a3ab4fd9f3448a49d259a4d2
([CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/47996897453)).
Feature audit integration baseline: 9d66552679080d9532f04bda9a3d6dfd8da336e6
([CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/47998123572),
in progress at review). Refresh evidence at final candidate selection.
No release claim, tag or hardware qualification.
