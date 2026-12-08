# ESP8266 AT Driver

Portable, cooperative, nonblocking ESP8266 AT driver in ISO C11, using
caller-owned storage and an application-owned UART/timebase. Development
is on main; this is a pre-release engineering baseline, not a hardware
qualified release.

## Implemented scope

- Bounded incremental text/binary parser, serialized AT transaction engine,
  terminal mailbox, URC dispatch, physical recovery and qualified bootstrap.
- Profile-gated typed Wi-Fi STA/AP configuration, scan, IPv4, MAC, hostname
  and DNS operations; optional capabilities depend on the build and instance.
- TCP/qualified TLS client stream and UDP datagram operations, active and
  supported passive RX paths, explicit network qualification.
- Optional buffered, IRQ and DMA UART engines and physical recovery decorator.
- Host regression/sanitizer matrix, HIL evidence checkers, native resource
  inventory and public API declaration/symbol/link audit.

Optional TCP server lifecycle is implemented for qualified ESP-AT 2.3
normal-mode, multi-link active RX with prebound stream storage. Other
command IDs and feature switches remain reserved. TLS transport
availability is not proof of certificate policy, authentication or secure
provisioning. No actual ESP8266/MCU board has been HIL-qualified. See
[command coverage](docs/COMMAND_COVERAGE.md) for precise distinctions.

## Build and verification

```sh
cmake -S . -B build -DESP8266_SANITIZERS=ON
cmake --build build
ctest --test-dir build --output-on-failure
./run_tests.sh
```

The full host matrix requires Linux, GCC, Clang, GNU binutils, Python 3.10+
and git. For library-only builds use BUILD_TESTING=OFF; to compile the
optional port engines add -DESP8266_BUILD_BUFFERED_PORT=ON. CMake target
esp8266 is the core, esp8266_buffered_port is the optional port library.
All translation units must share identical feature macro values, because
public type layouts can vary. See [configuration header](src/esp8266_config.h).
A compiled macro, firmware command stem or firmware capability alone does
not prove a usable driver operation. Use independently qualified profiles.

## Integration

1. Configure the board, UART, clock and physical boot/recovery controls.
2. Allocate disjoint static driver workspaces and any optional storage.
3. Supply an immutable port descriptor and exact profile registry. Controlled
   reset attach requires physical TX retirement, RX epoch retirement and
   independently established fresh normal AT mode.
4. Initialize, request start and service esp8266_process with explicit budgets
   in one serialized owner. Never call core APIs from IRQ or DMA callbacks.
5. Wait for qualified READY before submitting operations. A PENDING admission
   is not execution success; consume the matching terminal result and observe
   required TX quiescence. Never replay a transaction of UNKNOWN outcome.

The executable host fixture
[tests/host/test_port_integration.c](tests/host/test_port_integration.c)
illustrates static configuration, a buffered backend, controlled bootstrap,
fault containment, queue rearm and two consecutive sessions. It models the
module; it is not register-level firmware or evidence of actual boot.
For a bounded owner-service example see [owner_service.c](examples/owner_service.c).
See the [TCP server integration guide](docs/TCP_SERVER_GUIDE.md) for admission,
parent results, accepted sockets and graceful stop. For IRQ/DMA adapters and RTOS ownership see the [porting guide](docs/PORTING_GUIDE.md) and [feature audit/integration review](docs/ESP07B2B_REVIEW.md).

## Documentation

- [Public header (authoritative current API)](src/esp8266.h)
- [Hardware interface](src/esp8266_port.h)
- [Command coverage and deferred features](docs/COMMAND_COVERAGE.md)
- [Requirements](docs/requirements.md) and [architecture](docs/architecture.md)
- [Original proposed API design](docs/API.md)
- [Firmware compatibility](docs/AT_COMPATIBILITY.md)
- [Verification strategy](tests/README.md)
- [Resource inventory](docs/ESP07A3_REVIEW.md)
- [Public API audit](docs/ESP07B1_REVIEW.md)
- [Requirements traceability and release gates](docs/ESP07C1_TRACEABILITY.md)
- [Release checklist](docs/RELEASE_CHECKLIST.md)
- [Changelog](CHANGELOG.md)

No release tag without owner approval. License: [MIT](LICENSE).
