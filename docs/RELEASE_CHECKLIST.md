# Release checklist

Architecture approval recorded; release gates pending. No release claim.

- [x] Owner approves ESP-00 architecture and baseline decisions (2026-12-05). Further stage-specific design gates remain.
- [ ] Requirements traceable to actual tests; known limitations documented.
- [ ] Exact-checkout GCC and Clang C11 strict warnings, ASan/UBSan, parser tests, mocks and fuzz evidence.
- [ ] Minimal UART-only, full-feature and dependency configurations build.
- [ ] ARM Cortex-M smoke and ARMCLANG 6 evidence or explicit unavailable note.
- [ ] Exact firmware profile, artifact hash, GMR, hardware configuration recorded.
- [ ] HIL integrity, stress, network disconnect, reset, UART error and recovery evidence.
- [ ] Measured Flash/RAM/stack/throughput/CPU and service latency; distinguish estimates.
- [ ] Security review: input bounds, credentials, command injection, persistence, no replay.
- [ ] API/port documentation and examples correspond to tested behavior.
- [ ] Owner approves release; no tag before explicit approval.

Host tests, HIL and production qualification are separate. No support claim without matching evidence.
