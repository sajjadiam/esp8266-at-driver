# Release checklist

Status: software-validated and scoped external single-client HIL PASS; not a production release. See [requirements traceability](ESP08B4_TRACEABILITY.md)
for R01–R17 and the evidence gaps. This checklist is deliberately fail-closed:
host success does not close hardware gates, and a previous commit's CI does
not certify a new commit.

- [x] Owner approves ESP-00 architecture and baseline decisions (2026-12-05).
- [x] Map all 17 original requirements to available host test groups and open gaps.
- [x] Document implemented and deferred command scope, including TCP server.
- [x] Selected core SHA 3336f19: all GCC/Clang and configuration jobs successful.
- [x] Selected core parser fuzz campaign: 100000 runs completed in the Host matrix log; historical campaigns remain separate.
- [x] Selected core API/link and feature consistency checks, resource inventory and owner example compile checks passed in CI.
- [ ] Verify all original required functionality or obtain explicit narrower scope approval (R13 selected single-client bench HIL passed; full required scope not yet accepted).
- [ ] ARM Cortex-M target link and ARMCLANG 6 evidence or explicit approved exception; syntax smoke alone insufficient.
- [ ] Exact firmware artifact hash, GMR identity, hardware configuration and qualified profile recorded.
- [x] Scoped selected-core HIL: binary stop-and-wait integrity/endurance, network interruption, reset/UART fault containment and manual EN recovery ([report](HIL_VALIDATION_2026-12-12.md)).
- [ ] Broader HIL release scope, including ungated/reset variants as applicable, repeated recovery and final integrated workload.
- [x] Isolated Modbus TCP repeat endurance and bench linked Keil resources recorded ([follow-up](HIL_VALIDATION_2026-12-12.md#modbus-tcp-follow-up--2026-12-13)); prior UART fault and stack sizing defect remain open.
- [ ] Product linked Flash/RAM, stack high-water, throughput, CPU, service latency measured; native reports separate.
- [ ] Complete security review: input bounds, credentials, command injection, persistence and no replay.
- [ ] Verify all documentation and examples against the exact candidate.
- [ ] Explicit owner release approval, source archive checksum and version/tag decision.

## Selected board-test core (2026-12-12)

Exact source and build-input snapshot: [3336f192a446c5a0fd07d2357970ad6b3bf130a2](https://github.com/sajjadiam/esp8266-at-driver/commit/3336f192a446c5a0fd07d2357970ad6b3bf130a2).

- [Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462285): GCC, Clang and lifecycle/feature matrix passed, including API parameter and consumer link checks.
- [Matrix log](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462285/job/150578693175): parser fuzz campaign and direct-core stack inventory.
- [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462300): linked Cortex-M0+ resource inventory passed.
- [Hardware handoff](HARDWARE_HANDOFF.md): ordered board regression, separate DHCP/ARP diagnosis, 10000 verified TCP exchanges and resource/stack evidence.

The checked software gates apply only to the selected core SHA. Later
documentation commits do not certify themselves. Verify the exact
checkout and compare build inputs before using a descendant; any code
or build-input change requires fresh evidence. The scoped board trials are recorded in the [HIL report](HIL_VALIDATION_2026-12-12.md).
Final integrated ARMCLANG/Keil link and stack measurements, broader HIL,
complete security review, documentation/example consistency and owner release
authorization remain open. No tag or external Motor Driver change is authorized by this checklist.

Historical confirmed host baseline: c984870240a393e6cce34bb5652b7cec511bb042
([CI #100](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48025905634)).
See [exact-checkout evidence](ESP08B5_REGRESSION.md). Historical results do not replace the selected core evidence above.
Earlier fully passed baseline: 8cc6cc5bfc3f8da4a3ab4fd9f3448a49d259a4d2
([CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/47996897453)).
Feature audit integration baseline: 9d66552679080d9532f04bda9a3d6dfd8da336e6
([CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/47998123572),
in progress at review). Refresh evidence at final candidate selection.
No release claim, tag or hardware qualification.
