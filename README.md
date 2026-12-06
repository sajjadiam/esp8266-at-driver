# ESP8266 AT Driver

Portable, asynchronous, non-blocking ESP8266 AT driver in ISO C11 for MCU-independent embedded systems.

**Status: ESP-01 — approved headers and lifecycle APIs 01 (`esp8266_init`) and 02 (`esp8266_deinit`) only.** No AT command processing or hardware qualification exists yet. Other API declarations and feature switches describe the planned architecture, not implemented functionality.

## Design goals

- Application-owned UART and timebase; optional hardware controls.
- Cooperative execution, static caller-owned storage, multiple instances.
- Binary-safe incremental parser and serialized AT transactions.
- Independent hardware, firmware and software capability models.
- Bare-metal and RTOS integration without mandatory vendor dependencies.

## Engineering baseline

- [Requirements and acceptance criteria](docs/requirements.md)
- [Architecture and design review](docs/architecture.md)
- [Proposed API and port contract (architecture baseline)](docs/API.md)
- [API 01/02 review and current implementation constraints](docs/API_01_02_REVIEW.md)
- [Firmware compatibility and references](docs/AT_COMPATIBILITY.md)
- [Porting guide](docs/PORTING_GUIDE.md)
- [Release checklist](docs/RELEASE_CHECKLIST.md)
- [Verification strategy](tests/README.md)
- [Changelog](CHANGELOG.md)

Normal AT mode is the initial target. Wi-Fi and network transport will be introduced incrementally. Development is on main; subsequent stages extend the approved architecture. No release tag without owner approval.

License: [MIT](LICENSE).

## Build and host test

```sh
cmake -S . -B build -DESP8266_SANITIZERS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Configure optional features in `src/esp8266_config.h` or via compiler definitions shared by all translation units (including the library). Use `-DBUILD_TESTING=OFF` for a library-only build. On a Linux host with GCC and Clang, run `./run_tests.sh` for the five-configuration sanitizer matrix and freestanding syntax checks. See [verification](tests/README.md) for evidence and limits. The driver cannot yet communicate with a module. The next increment is API 03 (`esp8266_start`); development remains on `main` only.
