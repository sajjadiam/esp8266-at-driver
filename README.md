# ESP8266 AT Driver

Portable, asynchronous, non-blocking ESP8266 AT driver in ISO C11 for MCU-independent embedded systems.

**Status: ESP-00 — architecture proposal, awaiting owner review.** No driver code or hardware qualification exists yet.

## Design goals

- Application-owned UART and timebase; optional hardware controls.
- Cooperative execution, static caller-owned storage, multiple instances.
- Binary-safe incremental parser and serialized AT transactions.
- Independent hardware, firmware and software capability models.
- Bare-metal and RTOS integration without mandatory vendor dependencies.

## Engineering baseline

- [Requirements and acceptance criteria](docs/requirements.md)
- [Architecture and design review](docs/architecture.md)
- [Proposed API and port contract](docs/API.md)
- [Firmware compatibility and references](docs/AT_COMPATIBILITY.md)
- [Porting guide](docs/PORTING_GUIDE.md)
- [Release checklist](docs/RELEASE_CHECKLIST.md)
- [Verification strategy](tests/README.md)
- [Changelog](CHANGELOG.md)

Normal AT mode is the initial target. Wi-Fi and network transport will be introduced incrementally. Development is on main; implementation requires architecture approval. No release tag without owner approval.

License: [MIT](LICENSE).
