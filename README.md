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

## Development priority: feature isolation and target footprint

**Proposed next work package — not implemented or accepted.** Keep one portable
C11 library and preserve its general-purpose configurations. A consumer must
be able to select only the operations needed by its application at compile
time; a disabled feature should not retain executable paths or private data
merely because it is rejected by an instance mask at runtime. Do not create a
Motor Driver-specific fork of the core.

### Evidence and target application

- Motor Driver uses STM32G0B1CBT6 (Cortex-M0+, 128 KiB Flash, nominal 144 KiB
  SRAM), ARMCLANG 6.24, fixed 115200 8N1 UART, ESP-01S 1 MiB with commissioned
  ESP-AT 2.3.0.0, SoftAP/WPA2/DHCP and one simultaneous TCP client on port 502.
  The application owns Modbus MBAP, the register map and motor safety.
- On Motor Driver commit
  [1c1be13](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/1c1be13d4b05b449bc1b11b94cec129dfc6888d6),
  TEST_ESP8266 Keil reported Code=79632, RO=5836, RW=252, ZI=30468:
  85720 B Flash accounting (83.71 KiB), 30720 B static RAM. This is the
  **whole bench**, including USB programming bridge, ROM diagnostics, test
  logic and five 2048-byte RX buffers. It is not the portable library size.
  A matching MAP/AXF breakdown is not yet available.
- Existing [resource inventory](docs/ESP07A3_REVIEW.md) uses native object
  sizes, not a linked Cortex-M0+ image. [TCP server guide](docs/TCP_SERVER_GUIDE.md)
  reports native GCC -Os server-on delta +8152 B core text in the later
  regression, +280 B handle in the earlier matched measurement. Do not
  convert those numbers directly into STM32 Flash estimates.
- External HIL has demonstrated exact GMR bootstrap, SoftAP, WPA2, DHCP
  and 20/20 ICMP replies. TCP listener parent completed, but subsequently
  core entered FAULT/ESP8266_ERROR_PROTOCOL with zero post-attach UART
  errors or RX overflow; socket lifecycle and binary transfer remain
  unqualified. Capture the exact failing UART bytes/URC and fault source,
  reproduce in a host test, and fix the protocol defect independently
  from size work. Windows network-unreachable and ICMP failure do not
  establish the parser's root cause.
- Product planning target: **<= 10 KiB incremental Flash for the selected
  Wi-Fi driver plus STM32 UART adapter** (10240 B), excluding shared
  HAL/startup/Modbus and test harness. A provisional <=15 KiB result may
  be reviewed against the integrated application budget; neither value
  is measured or a release promise. The application reserves a proposed
  8 KiB for EEPROM, leaving 120 KiB executable with a desired 20% margin.
  See [Motor Driver memory budget](https://github.com/sajjadiam/stm32g0b1-motor-controller/blob/1c1be13d4b05b449bc1b11b94cec129dfc6888d6/docs/firmware/stages/FW-02-memory-budget.md).

### First baseline: existing switches, before any refactor

Use the following explicit numeric definitions consistently across the core,
optional ports and every consumer translation unit. This is a proposed
minimal server-only *application usage* of the current API, not a new
configuration guaranteed to pass the current build or HIL. TCP still
includes common/client paths at compile time. In particular verify the
typed server builder with the default table disabled and a supplied exact
profile command/rule table.

```text
ESP8266_ENABLE_WIFI=1
ESP8266_ENABLE_WIFI_STA=0
ESP8266_ENABLE_WIFI_AP=1
ESP8266_ENABLE_WIFI_SCAN=0
ESP8266_ENABLE_TCP=1
ESP8266_ENABLE_TCP_SERVER=1
ESP8266_ENABLE_UDP=0
ESP8266_ENABLE_TLS=0
ESP8266_ENABLE_IPV6=0
ESP8266_ENABLE_DNS=0
ESP8266_ENABLE_PING=0
ESP8266_ENABLE_SNTP=0
ESP8266_ENABLE_PASSIVE_RX=0
ESP8266_ENABLE_RX_LINEAR_BUFFER=1
ESP8266_ENABLE_RX_RING_BUFFER=0
ESP8266_ENABLE_RX_CALLBACK=0
ESP8266_ENABLE_TX_COPY=0
ESP8266_ENABLE_TX_STREAM=0
ESP8266_ENABLE_CUSTOM_AT=0
ESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0
ESP8266_ENABLE_PROFILE_ESP_AT_2_3=1
ESP8266_ENABLE_PROFILE_ESP_AT_2_2=0
ESP8266_ENABLE_PROFILE_NONOS_AT=0
ESP8266_ENABLE_CUSTOM_PROFILE=0
ESP8266_ENABLE_STATISTICS=0
ESP8266_ENABLE_LOGGING=0
ESP8266_ENABLE_EVENT_QUEUE=0
ESP8266_ENABLE_AUTO_RECOVERY=0
ESP8266_ENABLE_UART_RECONFIGURATION=0
ESP8266_ENABLE_PERSISTENT_CONFIG=0
ESP8266_ENABLE_BOOT_MANAGEMENT=0
ESP8266_ENABLE_SLEEP=0
```

Keep fault/status evidence even without optional statistics. Manual recovery
remains in the current core; disabling AUTO_RECOVERY does not remove it.
Volatile SYSSTORE=0 is still required by typed Wi-Fi admission; do not
confuse this with enabling persistent configuration writes. Use caller-owned
borrowed TX and one RX storage policy. Do not override derived NETWORK.
For diagnosis builds, enable only the needed counters/trace separately.

### Feature decomposition — proposed, not current macro names

| Priority | Candidate change | Required behavior |
| --- | --- | --- |
| P0 | Measure existing build switches and fix the protocol regression | Establish a reproducible minimal linked baseline before structural changes. |
| P1 | New `ESP8266_ENABLE_TCP_CLIENT` (default follows existing TCP) | Compile out outbound CIPSTART, remote-host validation, client reservation/URC and client-only response paths; keep shared send/read/close, accepted sockets and TCP server independent of the client. Audit both headers and implementations. |
| P1 | Independent active RX / passive RX selection (e.g. new `ESP8266_ENABLE_ACTIVE_RX`) | Remove unused receive grammar/delivery paths and private state, but keep enough bounded framing/URC detection to reject unexpected wire modes safely. Server currently requires active RX and linear or ring storage. No passive-server support implied. |
| P1 | Server executor and network qualification | Inspect QUERY/LIMIT/START/TIMEOUT, parent/child mailbox, planning/building, census, mode-setting and rule validation for duplicate work/state. Share a bounded internal transaction engine; retain parent result semantics, old-TX retirement and exact wire confirmation. Do not delete query or timeout steps just to meet a size target. |
| P2 | Separate reusable bootstrap from optional recovery methods | Evaluate independently selectable software reset, physical EN/reset/power-cycle and auto recovery, while preserving exact AT/GMR identity, fresh RX epoch, and fail-closed session handling. No unsafe attach shortcuts. Keep at least one appropriate recovery path in the product. |
| P2 | Compact exact-profile and command resources | Avoid full default tables and dense per-command/per-form rule arrays where a sparse immutable table suffices. Evaluate indexed/packed descriptors and sharing canonical strings without unsafe packed accesses. Preserve stable public command IDs and profile admission; never promote unobserved firmware capabilities. |
| P2 | Split AP/STA/shared Wi-Fi and optional Wi-Fi services | Audit compile gates for AP config, DHCP/IPv4, MAC/lease operations, STA join, scan, hostname and DNS. Further subfeature macros only where measured benefit justifies them. Keep SoftAP + volatile configuration + DHCP and IPv4 qualification in the minimal server configuration. |
| P3 | Optional port engines and diagnostic surfaces | Exclude unused generic buffered/IRQ/DMA/recovery decorators and optional logging/event/statistics. Keep required fault records and bounded port contracts; avoid duplicating MCU HAL inside the portable library. |

Focus measurement on `src/esp8266.c` (currently 8484 lines, where much of
the shared state machine, typed admission, profile handling, recovery,
network and server execution lives), `esp8266_server.h`,
`esp8266_server_state.h`, `esp8266_parser.c`,
`esp8266_transaction.c` and `esp8266_response.c`. Rank by retained
function/RO-data size and reachability in the linked image, not source
line count. Splitting translation units can improve ownership and library
link granularity but is not by itself a size optimization. Do not clone
parallel state machines for each preset.

One simultaneous accepted connection does **not** mean CIPMUX=0 or link ID
zero. ESP-AT 2.3 listener uses multi-link normal mode. Existing API requires
prebound storage for all five firmware-assigned link IDs even with server
limit one. A future optional compact single-accepted-stream storage model
may map arbitrary valid link IDs to one payload arena and retain session/
generation identity, reject unexpected second links and prevent stale
buffer reuse. Treat it principally as RAM optimization, not presumed Flash
saving. Keep current storage model until tested. MBAP maximum ADU 260 B
does not bound arbitrary +IPD/TCP chunks: stream segmentation/coalescing,
backpressure, overflow and close ordering must be verified before reducing
buffers or adopting passive RX.

### Configuration contract and measurement gates

1. Add opt-in named build presets (e.g. minimal core, SoftAP TCP server,
   TCP client, full supported features) with explicit consumer-overridable
   numeric macros. Preserve existing defaults/API for existing builds.
   Derived internal switches should express shared dependencies, not
   require enabling outbound clients merely to use stream I/O. Reject
   illegal combinations at preprocessing/configure time. Distinguish
   compiled feature, runtime opt-in, exact-profile support and observed
   firmware evidence; reserved macros must be identified as such.
2. Provide a single configuration contract: CMake cache/options or an
   optional user config header plus compiler -D overrides with documented
   precedence; propagate resolved ABI-affecting definitions PUBLIC to
   consumers and optional ports. Require a clean rebuild and consider a
   link-time configuration signature for mismatched translation units.
   Do not use per-application header layout overrides with a differently
   compiled archive. Audit disabled APIs, symbols, strings, fields and
   reachable branches, not only runtime rejection.
3. Extend `tools/resources/resource_report.py` and CI with a real
   Cortex-M0+ linked fixture exercising bootstrap, AP/DHCP, network
   qualification, listener, accept, binary read/send, close and recovery.
   Prevent link-time dead elimination of the exercised functionality.
   Measure matched full/current/minimal builds with identical fixture,
   compiler, linker, startup and flags; record per-object/per-symbol
   Flash, load-region size including alignment, RW/ZI, caller-owned
   buffers, sizeof(handle), stack frames and linked call-chain analysis.
   Use separate common-platform baseline and production-like adapter
   for the incremental library+UART budget; report core-only numbers too.
4. Compare ARM GCC -Os with function/data sections and --gc-sections,
   then LTO on/off; separately compare Keil ARMCLANG 6.24 current settings
   and -Oz/LTO with the same selected feature set. Keep debug/diagnostic
   builds for fault investigation. Publish MAP, ELF/AXF, size report,
   configuration, toolchain/revision and before/after deltas as CI
   artifacts. Native x86 object reports remain useful for regression
   trends only. No claim of target savings until a matched link.
5. Extend existing host sanitizer and API declaration/symbol/link matrix
   with server-only (client disabled), client-only, neither, AP-only,
   each RX policy, default-table/custom-AT disabled, and invalid
   dependency combinations. Check no retained client-only CIPSTART path
   in the linked server-only fixture. Keep parser partition invariance,
   binary NUL/CR/LF, fragmented/coalesced +IPD, partial TX, prompt and
   SEND OK, BUSY/ERROR, timeout, disconnect/reconnect, arbitrary link ID,
   stale identity, overflow and UNKNOWN outcome tests. No dynamic
   allocation, unbounded service or silent loss. Do not weaken fault
   handling, deadlines or profile checks to save Flash.
6. Re-run the real ESP-AT 2.3 HIL before claiming the minimal preset is
   qualified. First resolve the known protocol fault, then listener
   connection lifecycle, binary echo, full MBAP frames and endurance.
   Motor control, link-loss authority and request replay policy stay
   outside this library. Measure target UART service gap, stack high
   water and worst-case service time under concurrent product load.

References: [configuration header](src/esp8266_config.h),
[architecture](docs/architecture.md), [TCP server guide](docs/TCP_SERVER_GUIDE.md),
[ESP-AT 2.3 TCP/IP commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html),
[GCC optimization options](https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html),
[GNU linker options](https://sourceware.org/binutils/docs/ld/Options.html).
This is a development plan for this repository; no Motor Driver source,
vendor snapshot, compiler settings, memory reservation or release status
is changed by this document.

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
- [Requirements traceability and release gates](docs/ESP08B4_TRACEABILITY.md)
- [Release checklist](docs/RELEASE_CHECKLIST.md)
- [Changelog](CHANGELOG.md)

No release tag without owner approval. License: [MIT](LICENSE).
