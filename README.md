# ESP8266 AT Driver

Portable, cooperative, nonblocking ESP8266 AT driver in ISO C11, using
caller-owned storage and an application-owned UART/timebase. Development
is on main; this is a pre-release engineering baseline, not a hardware
qualified release.

**Current qualification (2026-12-12):** selected software-validated core
[3336f19](https://github.com/sajjadiam/esp8266-at-driver/commit/3336f192a446c5a0fd07d2357970ad6b3bf130a2).
[Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462285)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462300)
passed GCC/Clang sanitizer tests, feature/lifecycle/API audit and linked
Cortex-M0+ resource inventory. The previous board-tested baseline is
[dd308077](https://github.com/sajjadiam/esp8266-at-driver/commit/dd308077e09a1f87056feb9a78b47bc44abf4982).
The selected core includes partial command echo/TX fairness fixes,
optional verified ATE0, software-reset echo handling, typed SoftAP DHCP
diagnostics and measured memory/stack optimizations.

**Selected-core hardware result (2026-12-12): PASS for the observed
single-client SoftAP/TCP bench scope.** Both configured echo-on and
verified ATE0 stop-and-wait endurance runs completed 10,000 exchanges
each; shared RX containment, overflow, TCP close, WLAN interruption,
ESP-only reset containment and manual same-handle recovery passed
their scoped gates. See the [hardware validation report](docs/HIL_VALIDATION_2026-12-12.md)
for exact revisions, build settings, measured results, negative-test
semantics and limitations. The [hardware handoff](docs/HARDWARE_HANDOFF.md)
and [release checklist](docs/RELEASE_CHECKLIST.md) remain applicable.
The [Modbus TCP follow-up](docs/HIL_VALIDATION_2026-12-12.md#modbus-tcp-follow-up--2026-12-13) records 10,044 verified exchanges on repeat, a prior unresolved UART FE/NE fault, and measured bench resources. Final product resource/stack measurements, DHCP/ARP and UART root cause, and broader hardware qualification remain open. No production
release is authorized. Earlier freeze and resource snapshots below are historical.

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
provisioning. The selected core has passed the scoped external single-client TCP HIL
recorded in the [validation report](docs/HIL_VALIDATION_2026-12-12.md).
This is not a hardware-qualified production release. See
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

The host matrix archives Clang Cortex-M0+ non-LTO direct-core
stack-chain JSON for standard SoftAP, low-memory SoftAP and full
switches. The matrix log also covers low-memory SoftAP without DHCP
diagnostics. Each report records compiler, flags, static frames, direct
call graph, selected roots and unresolved external/indirect calls.
It is an inventory, not a firmware stack bound. See the
[resource evidence and handoff](docs/HARDWARE_HANDOFF.md#resource-evidence).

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

## Historical external hardware test evidence — 2026-12-08

Historical commissioning record; the blocked TCP result below is superseded
for the selected core by the [2026-12-12 HIL report](docs/HIL_VALIDATION_2026-12-12.md).

**Status: partial HIL PASS; TCP connection/data path BLOCKED.** These are
owner-reported board tests in the external Motor Driver repository, not
host simulations and not a release qualification of all configurations.
The integrated library snapshot is
[8120ae46](https://github.com/sajjadiam/esp8266-at-driver/tree/8120ae46a797e49cd762bdd524db755b1260dcd1),
vendored by
[Motor Driver f9363d5](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/f9363d56c0998c5b898a2f54dccd3a397fd1348d).
Subsequent commits in this library must be retested on hardware.

### Board, port and firmware identity

- STM32G0B1CBT6, Cortex-M0+, Keil ARMCLANG 6.24, standalone
  TEST_ESP8266 target, motor disconnected during commissioning.
- ESP-01S/ESP8266EX, 3.3 V, 26 MHz crystal, JEDEC EF 40 14,
  detected SPI flash 1 MiB. No exact flash part-number qualification.
- STM32 USART3 PB8 TX/PB9 RX (AF4), ESP UART0 GPIO3 RX/GPIO1 TX,
  115200 8N1, no hardware flow control. Nominal 16 MHz PCLK,
  BRR=139. PC13 open-drain EN with external pull-up; GPIO0 grounded
  manually for download, released for normal boot. Interrupt RX ring
  and bounded cooperative register-level TX, TC-based retirement.
  ROM diagnostic uses 74880 baud. Optional portable IRQ/DMA engines
  are not the board's tested UART backend.
- Original AT version 1.7.4.0, NONOS SDK 3.0.5-dev(52383f9),
  compiled Aug 28 2020 14:37:33. Direct AT/GMR passed; this identity
  is not admitted by the implemented ESP-AT 2.3 typed server path.
- New image built from official ESP-AT source
  795c42d8f3ddb90544ade142433cec788711270c and RTOS SDK
  c965e03d2b7418b085c394dc98c6a0d3371c2abd. ESP8266_1MB,
  DOUT/40 MHz, UART0 TX1/RX3, flow control disabled, OTA disabled.
  [Build record](tools/firmware/README.md) and
  [successful CI run 48068123756](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48068123756).

Exact commissioned GMR metadata (wire response includes echo, CRLF,
blank line and terminal OK; 185 bytes total):

```text
AT version:2.3.0.0(2522d50 - ESP8266 - Aug 13 2025 08:41:04)
SDK version:v3.4-112-gc965e03d
compile time(795c42d8):Dec  8 2026 13:16:30
Bin version:2.3.0(ESP8266_1MB)
```

This identity is specific to the commissioned artifact; rebuilding may
change the compile-time field. Never spoof or wildcard it merely to
force profile admission.

### Commissioning and independent transport evidence

These tests exercise the external MCU UART, EN/strap handling and USB
programming bridge, **not** the portable AT transaction engine.

| Test | Result | Recorded evidence |
| --- | --- | --- |
| Original AT/GMR probe | PASS, functional only | Motor Driver c4d10df; AT=10 B, GMR=121 B, TX=12 B, zero probe faults/overflow/timeout; 545 cumulative boot UART errors, truncated boot capture. |
| UART download boot | PASS | Initial mode 3/6 was normal flash boot; corrected GPIO0 strap yielded mode 1/7, 51-byte capture, zero capture errors/overflow. |
| Direct ROM SLIP SYNC | PASS | 906af3a; two attempts, 92 TX bytes, 96 RX bytes, eight valid replies, zero malformed/status/UART/overflow faults. First attempt had no response; cause unproven. |
| USB CDC to ROM Flash ID | PASS with workaround | 16d54dc; esptool 5.7.0, same verified ROM session, no-reset-no-sync/no-stub. 1516 TX and 1140 RX cumulative bridge bytes, zero USB/UART faults, high-water 10 B. |
| Original full flash backup | PASS | 1048576 B in 96.4 s (87.0 kbit/s). Independent second read in 97.2 s, binary comparison identical. |
| New firmware programming | PASS | 1048576 B (576997 compressed) written at 0 in 57.5 s, esptool hash verified. |
| Independent post-write readback | PASS | 1048576 B in 96.8 s, binary comparison with candidate identical before first normal boot. Local candidate SHA256 was not independently reported. |
| New firmware normal boot and AT/GMR | PASS | state=9, at_ok=gmr_ok=1, AT=10 B, GMR=185 B, boot=300 B, no truncation/probe faults/overflow/timeout, max service gap 1 ms. 223 cumulative boot UART errors; do not attribute all to baud mismatch without a trace. |

Programming bridge troubleshooting: early SYNC echoed nonzero bytes
while still in normal AT mode. Subsequent bridge/esptool attempts
failed with Windows serial configuration error 31. A successful
sequence established ROM mode and direct SYNC first (bench requests
3 -> state 18, 5 -> state 22, 6 -> state 14), without intervening reset,
then used esptool `--before no-reset-no-sync --after no-reset`.
Flash ID used `--no-stub`; full read/write used the RAM stub.
Root cause of Windows serial configuration failure is unresolved.
Both full-flash read and write directions were exercised, not
continuous transport endurance. Backups remain local; do not commit
module flash contents, unique addresses or credentials.

### Portable driver HIL and external network observations

| Test | Result | Evidence / scope |
| --- | --- | --- |
| Exact-profile clean-session attach | PASS (owner confirmation) | [67815f6](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/67815f69dcab026cb5d13ff33f7b49774780c209); request 1 -> state 9, request 7 -> state 24. Owner confirmed expected READY, synchronized=1, session=1, matched profile, TX=12/RX=195 B and zero core faults/UART errors/overflow. No raw Watch dump supplied for this run. |
| Typed volatile SoftAP setup | External PASS | [4cf0481](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/4cf0481d9a8038c07ba23f3d95241cdf947e88a1); request 8 executes SYSSTORE=0, CWMODE=2, CWSAP, CWDHCP=1,2 and CIPAP?. Bench SSID MotorDriver_TEST, WPA2-PSK, channel 6, station limit one. Internal per-command Watch was not provided for the successful external run. |
| DHCP and IPv4 | PASS | Windows DHCP enabled, client 192.168.4.2/24, gateway and DHCP server 192.168.4.1, lease 7200 s. |
| ICMP reachability | PASS in AP-only run | 20 sent / 20 received, 0% loss, min/rounded mean/max 2/4/7 ms. ICMP is handled by ESP8266, not STM32. |
| TCP listener initialization | Partial PASS | [1c1be13](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/1c1be13d4b05b449bc1b11b94cec129dfc6888d6); request 9 completes 11 configuration steps, result_status=0, outcome=2 (SUCCEEDED), last server_phase=5 (LISTENING), done=1. Later fault invalidates current qualification. |
| Accepted TCP connection and close | FAIL / BLOCKED | No accepted connection observed, bench fault=7, core FAULT/ESP8266_ERROR_PROTOCOL. Windows connect to 192.168.4.1:502 failed with WinError 10051 (network unreachable). |
| Binary TCP echo, send/read, reconnect and endurance | NOT TESTED | No successful application data exchange yet. |
| Modbus TCP MBAP, phone app and motor integration | NOT TESTED | Outside the portable AT library; follow successful TCP transport HIL. |

TCP trial configuration: normal multi-link mode, active RX, CIPDINFO=0,
five disjoint linear 2048-byte buffers (firmware IDs 0..4), server limit
one, port 502, idle timeout 60 s. No outgoing TCP client, motor command,
UDP, TLS or passive RX used in this trial. Listener setup first qualified
MUX/RX mode and empty census, set modes, requalified and disabled DINFO,
then used the server parent QUERY/LIMIT/START/TIMEOUT sequence.

### Open failure — priority regression

After listener initialization, the latest owner Watch reports
`g_wifi_tcp.fault=7`, `accepted_seen=0`, core FAULT and
`g_wifi_core.last_error=ESP8266_ERROR_PROTOCOL`, zero post-attach UART
errors and RX overflow, max service gap 1 ms. The retained server phase
5 is historical; it does not prove the listener remains active after
fault. Windows subsequently reported Wi-Fi still associated to
MotorDriver_TEST, WPA2-Personal/CCMP, channel 6, RSSI -49 dBm,
54 Mbps PHY link rates, but 4/4 ICMP requests timed out. No successful
TCP handshake or CONNECT/CLOSED lifecycle was demonstrated.

**2026-12-09 follow-up, owner-reported HIL:** the retained trace contains
1160 bytes, zero dropped, and the final 36 bytes are a valid
`+STA_CONNECTED:"<mac>"\r\n` notification (unique MAC omitted).
First fault: PROTOCOL, TRANSACTION source, READY driver, IDLE transaction,
ID 0, zero UART faults. Core RX advanced 1282 -> 1318, TX remained 348.
The classifier lacked SoftAP notification recognition. The fix recognizes
the three documented quoted SoftAP notifications under WIFI_AP with bounded
MAC/IPv4 validation, consumes them independently of transaction ownership,
and preserves TCP link identity/table validity. No station table or new
public API is added. Host regressions use a synthetic MAC with the same
36-byte wire shape; DHCP and disconnect lines are synthetic fixtures.
Malformed recognized notifications still fault. See the [ESP-AT 2.3
message reports](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html).
Windows reported a link-local 169.254/16 address and WinError 10051;
the DHCP failure is not established as a consequence of the classifier
fault. Repeat DHCP/IP, listener, accept/close, reconnect and binary HIL
with the fixed revision before claiming qualification.

### Resource evidence and reproducibility

Keil TEST_ESP8266 on 1c1be13: Code=79632, RO=5836, RW=252, ZI=30468,
0 errors/0 warnings; Flash accounting 85720 B, static RAM 30720 B.
This is the complete test target, not the library alone. GNU ARM
six-target compile/link and RS485 regression passed; those are build
checks, not HIL. No matching MAP/AXF decomposition, production linked
footprint, stack high-water, sustained UART load or motor timing
evidence yet. No release status or feature qualification beyond these
specific observations.

Authoritative external test procedures and earlier observations:
[Motor Driver TEST_ESP8266 README, exact tested revision](https://github.com/sajjadiam/stm32g0b1-motor-controller/blob/1c1be13d4b05b449bc1b11b94cec129dfc6888d6/firmware/MotorDriver/Tests/ESP8266/README.md).
Latest TCP fault and Keil size are owner-reported observations from
2026-12-08 not yet incorporated into that external README. No raw
transcript archive is claimed here. This section supersedes historical
statements of no external board testing, not the release gates.

## Development priority: feature isolation and target footprint

**Historical work package P0–P4-02 — incremental changes implemented.** The following snapshots predate the selected-core [HIL result](docs/HIL_VALIDATION_2026-12-12.md); broader qualification remains open. Keep one portable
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

### Cortex-M0+ resource measurement

The optional host-side tool `tools/resources/target_report.py` measures
the existing five core translation units with ARM bare-metal GCC and an
explicit linker-root fixture. It does not change the library build or
require a particular MCU in production. Example:

```sh
python3 tools/resources/target_report.py --quick --output /tmp/esp8266-target
```

Remove `--quick` for the optimization/section/GC/LTO matrix. Requires
`arm-none-eabi-gcc`, GNU ARM binutils and newlib. Use a fresh output
directory. The Cortex-M0+ resource workflow archives ELF, MAP, section
accounting, symbols, caller-storage sizes and available stack frames.
Compare identical presets, roots, toolchain versions and optimization flags.
The minimal core preset retains ESP-AT 2.3 profile admission; the native
minimal inventory disables it, so the two are not equivalent.

The fixture is link-only, not executable firmware or HIL. Its roots
retain selected operations, not a complete application. It excludes
the exact application-owned profile tables, UART adapter and startup;
the reported caller-owned RAM uses illustrative buffer capacities.
All-switches builds include reserved switches, not proof of implemented
capabilities. The per-function stack report is not a worst-case call-chain
bound. The initial ARM baseline and subsequent successful linked inventories are
recorded below and in the hardware handoff.

### Minimal typed SoftAP server configuration

Use the following explicit numeric definitions consistently across the core,
optional ports and every consumer translation unit. This is a minimal
server-only *application usage* of the current API.
Native host coverage does not qualify HIL. Supply an exact profile
command/rule table when the default table is disabled.

```text
ESP8266_ENABLE_WIFI=1
ESP8266_ENABLE_WIFI_STA=0
ESP8266_ENABLE_WIFI_AP=1
ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=1
ESP8266_ENABLE_WIFI_SCAN=0
ESP8266_ENABLE_TCP=1
ESP8266_ENABLE_TCP_CLIENT=0
ESP8266_ENABLE_TCP_SERVER=1
ESP8266_ENABLE_SERVER_SHARED_RX=0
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
ESP8266_ENABLE_COMPACT_PROFILE_RULES=0
ESP8266_ENABLE_STATISTICS=0
ESP8266_ENABLE_LOGGING=0
ESP8266_ENABLE_EVENT_QUEUE=0
ESP8266_ENABLE_SOFTWARE_RESET=1
ESP8266_ENABLE_POWER_CYCLE=1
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
Keep WIFI_AP_DHCP_DIAGNOSTICS=1 for initial board diagnosis; set it to 0
only for the later product configuration when those readback APIs are
not needed. Clean-rebuild when changing any feature switch.

### SoftAP diagnostic readback (before listener start)

After qualifying SYSSTORE=0, SoftAP mode and configuration, consume
each command's terminal result before admitting the next operation.
All typed calls require matching build/runtime features and exact
profile authorization. For a caller-supplied profile, add read-only
standard OK/ERROR rules for CWDHCP QUERY, CWDHCPS QUERY and CWLIF EXECUTE
with zero effects and applicable firmware capability requirements.

| API (esp8266_ prefix omitted) | Wire | Owned successful result |
|---|---|---|
| wifi_query_dhcp_server | AT+CWDHCP? | dhcp_state_valid, dhcp_state (bit 0 STA, bit 1 AP) |
| wifi_qualify_ap_ipv4 | AT+CIPAP? | interface_ipv4_valid, interface_ipv4 |
| wifi_query_ap_mac | AT+CIPAPMAC? | interface_mac_valid, interface_mac |
| wifi_query_dhcp_pool | AT+CWDHCPS? | dhcp_pool_valid, dhcp_pool (lease seconds) |
| wifi_list_dhcp_stations | AT+CWLIF | response_length, response_truncated |

Read DHCP state first: an unknown or changed AP DHCP bit invalidates
cached AP subnet/pool evidence. Qualify AP IPv4 next, then read the pool
only with known enabled DHCP. Do not equate ACK or pool readback to a
client successfully acquiring an address.

For CWLIF, pass disjoint caller-owned response storage, retain it until
terminal result consumption, and decode only on successful terminal OK.
Construct a const buffer with the reported response_length, not capacity,
and call esp8266_wifi_station_next with an offset initially zero until
NO_DATA. Truncation retains only a prefix of whole validated rows; a
successful empty list or a truncated list is not proof of no associated
stations. CWLIF cannot report static-IP clients. Rows are observations,
not socket handles or a deduplicated association snapshot.

The current typed Wi-Fi admission requires pristine socket ownership;
these diagnostics are pre-listener operations, not live queries through
an owned TCP server. Do not stop or reset a live listener implicitly to
perform diagnosis.

Optional config.disable_command_echo (default false for zero-initialized
configurations) verifies ATE0 after exact ESP-AT 2.3 identity and before
READY, including bootstrap after recovery. Echo-on command continuation
is still supported independently. The changed public layouts require a
clean rebuild of all translation units.

### Corrective development resource snapshot

Matched ARM GCC 13.2.1 Cortex-M0+, -Os GC+LTO linked fixture measurements:
[baseline dd308077](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48535074937)
and [snapshot 8ba131f](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48949838288).
The comparison contains no changes to inventory scripts or fixture roots.

| Fixture | Baseline Flash (B) | Snapshot Flash (B) | Delta (B) | Baseline RAM (B) | Snapshot RAM (B) |
|---|---:|---:|---:|---:|---:|
| softap_server | 36440 | 38940 | +2500 | 12296 | 12336 |
| softap_server_low_memory | 35696 | 38220 | +2524 | 4104 | 4144 |
| softap_server_shared_rx | 36628 | 39128 | +2500 | 4104 | 4144 |
| tcp_client | 31800 | 33180 | +1380 | 12128 | 12136 |
| full_switches | 50748 | 53616 | +2868 | 12776 | 12816 |

These are fixture totals, not standalone driver or Keil product costs.
The low-memory fixture grows 7.07% in Flash and 40 B static RAM.
Do not claim resource savings versus the board-tested baseline yet.
At this historical snapshot, stack-chain and product MAP/high-water
comparison remained outstanding. See the current evidence below.

### Optional SoftAP DHCP diagnostics isolation

`ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS` defaults to
`ESP8266_ENABLE_WIFI_AP`. Set it to 0 for a product build that does not
need typed CWDHCP?/CWDHCPS?/CWLIF diagnostics. The four diagnostic public
symbols and their dedicated candidate/result fields are then absent.
AP configuration, DHCP enable/disable, lease configuration, CIPAP? and
CIPAPMAC? remain available. This is a build-only switch; no runtime
capability bit is added. Use 1 for the forthcoming DHCP/ARP bench
diagnosis. Compile every translation unit with identical feature values.

Matched ARM GCC 13.2.1, Cortex-M0+, -Os GC+LTO measurements at
[a386c78](https://github.com/sajjadiam/esp8266-at-driver/commit/a386c78df075d06544432272844bb706d5865552)
([ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48951528059)):

| Low-memory fixture | Flash (B) | Static RAM (B) |
|---|---:|---:|
| dd308077 hardware-tested baseline | 35696 | 4104 |
| Diagnostics enabled | 38220 | 4144 |
| Diagnostics disabled | 36956 | 4112 |
| Saving (enabled minus disabled) | 1264 | 32 |

The application roots and buffer sizes are unchanged between the two
new presets. These are linked fixture totals, not Keil product costs.
At that historical measurement, the disabled build was 1260 B Flash
and 8 B RAM above the hardware baseline; full feature matrix validation
was pending. The selected 3336f19 core now passes the complete matrix.
No hardware qualification follows from the size report.

### Current measured resource and stack evidence (2026-12-12)

Selected core 3336f19, ARM GCC Cortex-M0+, -Os GC+LTO linked fixture:

| Fixture | Flash (B) | Static RAM (B) |
|---|---:|---:|
| minimal_core | 17000 | 1288 |
| default | 36984 | 12112 |
| softap_server | 38724 | 12304 |
| softap_server_low_memory | 37924 | 4112 |
| softap_server_low_memory_no_dhcp_diagnostics | 36652 | 4096 |
| tcp_client | 32884 | 12096 |
| full_switches | 52792 | 12704 |

The product fixture is +956 B Flash and -8 B static RAM relative to
the historical 35696/4104 B board-baseline fixture. Disabling DHCP
diagnostics in the selected low-memory fixture saves 1272 B Flash
and 16 B static RAM. Relative to the earlier corrective 38220/4144 B
fixture, the net recovery including feature isolation is 1568/48 B.
These are not actual Keil application totals.

Clang Cortex-M0+ non-LTO direct-core graph for the low-memory fixture
without DHCP diagnostics: wifi_configure_ap 548 B, process 544 B,
server_start 460 B, send 436 B. These are graph estimates, not stack
allocation requirements; runtime helpers, callbacks, interrupts, LTO
and application frames are excluded. Measure board high-water and
service gaps. See the [current handoff evidence](docs/HARDWARE_HANDOFF.md#current-measured-candidate-2026-12-12)
for test order, resource sources and endurance acceptance.

### Feature decomposition — staged implementation and proposed work

`ESP8266_ENABLE_TCP_CLIENT` defaults to `ESP8266_ENABLE_TCP`. Set it to 0
for a typed server-only build. TCP stream support and inbound server sockets
remain available. UDP retains the shared connect API when enabled; TLS-only
keeps its existing unsupported connect stub. This is a build-only switch,
not an instance capability bit. Raw AT and default command table settings
remain independent; this switch does not prohibit raw CIPSTART. Host and
linked target CI must qualify this change before claiming target savings.

Local native evidence (base archive `1bd78c8`, x86-64, `-Os`,
freestanding, five core objects, GNU `size`, before linking):

| Compiler | Client ON text (B) | Client OFF text (B) | Reduction (B) |
| --- | ---: | ---: | ---: |
| GCC 14.2 | 56079 | 54708 | 1371 |
| Clang 17 | 56623 | 55296 | 1327 |

Object data is unchanged (776/784 B respectively); BSS is zero in both
variants, excluding caller-owned storage. API and feature audits and
focused sanitized server/UDP regression pass; the full local matrix hit
its execution time limit. Target ELF and HIL qualification are pending.
These object sizes are not linked target Flash or application RAM.

#### Passive RX isolation (P1-02)

The existing `ESP8266_ENABLE_PASSIVE_RX=0` now removes the private passive
IPD and CIPRECVDATA decoder declarations, definitions and dispatcher
fields. Prefix recognition stays unconditional: an unexpected passive
response must fail closed, not be parsed as ordinary AT text. Active IPD,
frame deadlines, sticky framing loss and public connection/handle fields
are unchanged. Observed receive mode remains part of network qualification.
The switch does not remove raw command table entries or add an ACTIVE_RX
switch. Compile every translation unit with the same configuration.

Measured against local P1-01 (`6cc9cb6`), identical minimal SoftAP server
switches (TCP_CLIENT=0, PASSIVE_RX=0), x86-64, `-Os`, freestanding,
function/data sections, five core objects, GNU `size`, before linking:

| Compiler | Before text (B) | After text (B) | Reduction (B) |
| --- | ---: | ---: | ---: |
| GCC 14.2 | 54701 | 53403 | 1298 |
| Clang 17 | 55301 | 53668 | 1633 |

Object data remains 728 B (GCC) / 768 B (Clang); object BSS remains zero.
The native private dispatcher input decreases from 48 to 32 B; the public
handle (1176 B) and connection (120 B) are unchanged in this configuration.
These are not linked ARM Flash, target stack or application RAM measurements.
Local strict C11 ASan/UBSan: focused GCC/Clang tests in default, passive-off,
minimal core, minimal SoftAP server and UDP/passive-off builds pass; disabled
passive primitive tests skip by design and rejection is exercised in the
active dispatcher. The disabled parser rejects unsolicited receive-data,
passive notifications under active grammar and attempts to authorize a
disabled passive grammar across 24 chunk sizes each. Server READY rejection
is checked with a qualified active network, alongside normal server lifecycle.
Four default/passive-off CTest runs (49 tests each), API/feature audits and
two 100000-run parser fuzz campaigns pass. The fuzz linker emitted an
`.eh_frame_hdr` diagnostic but exited successfully; no sanitizer failure
was reported. Full shell regression matrix, ARM ELF and HIL are not claimed.

#### Linked target evidence after P1-02

GitHub Actions [48249146477](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48249146477)
(HEAD `a96cff2`), Cortex-M0+, ARM GCC 13.2.1 / GNU ld 2.42, compared
with baseline [48090016858](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48090016858).
The SoftAP server roots and fixture capacities are unchanged; CLIENT is
now explicitly off, PASSIVE_RX remains off. The host matrix also passed
([48249146547](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48249146547)).

| Preset | Baseline GC (B) | P1-02 GC (B) | Baseline GC+LTO (B) | P1-02 GC+LTO (B) |
| --- | ---: | ---: | ---: | ---: |
| Minimal core | 18544 | 17604 | 16592 | 15932 |
| Default | 36064 | 36064 | 35192 | 35192 |
| SoftAP server | 37708 | 36396 | 35940 | 35560 |
| TCP client | 32856 | 31872 | 31756 | 31512 |
| Full switches | 50212 | 50212 | 49096 | 49096 |

Static fixture RAM is unchanged. With identical SoftAP server roots and
all other switches held fixed at P1-02, TCP_CLIENT=1 gives 36736 B GC /
35832 B GC+LTO versus 36396 / 35560 B with TCP_CLIENT=0. This is a
link-root inventory, not application or HIL qualification.

#### Built-in command table isolation (P1-03)

With DEFAULT_COMMAND_TABLE=1 and CUSTOM_AT=0, the built-in ESP-AT 2.3
fallback omits stems for disabled features. CUSTOM_AT=1 retains the full
59-entry mapping, even if a typed feature is disabled. The fixed command
IDs, table count and explicit instance/profile table precedence remain
unchanged; omitted entries return UNSUPPORTED without writing output.
CIPRECVMODE remains available for active-mode qualification; SYSSTORE
remains available for volatile Wi-Fi preparation. Explicit profile tables
are not filtered. See the [ESP-AT 2.3 Wi-Fi command reference](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Wi-Fi_AT_Commands.html)
and [TCP/IP command reference](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html).

Native `-Os`, freestanding, function/data sections, identical minimal
SoftAP switches except DEFAULT_COMMAND_TABLE=1 in both revisions:
`esp8266.c` object text 45602 -> 45316 B (GCC 14.2), 45939 -> 45653 B
(Clang 17). Both save 286 B; data/BSS unchanged. Non-null table entries
59 -> 31; pointer-array size unchanged. No saving is expected for an
already table-disabled build. Focused strict C11 ASan/UBSan runs of
builder, bootstrap and server executor across nine configurations per
compiler pass (conditional skips included). Server executor also tests
built-in fallback. Host CI [48250554452](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48250554452)
and target CI [48250554401](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48250554401)
passed for `fc532f9`. With identical roots, the new SoftAP table-enabled
preset measures 36780 B GC / 35920 B GC+LTO versus 36396 / 35560 B with
no built-in table. This measures the cost of the pruned table, not a
before/after saving on ARM; the earlier CI had no table-enabled control.

#### Text-only dispatcher isolation (P1-04)

When the derived NETWORK switch is 0, the dispatcher no longer calls the
IPD decoder or binary offer/discard path. It still recognizes +IPD and
+CIPRECVDATA, arms the header deadline, and rejects a subsequent header
octet with sticky LOST. The READY executor continues to reject HEADER as
soon as it observes the prefix in this build. A fabricated binary state
cannot deliver, discard or commit payload through the dispatcher. The
low-level framing primitives remain available for independent tests;
section GC removes their unused binary code from the linked core.
Network-enabled grammar and the response classifier are unchanged:
unsolicited Wi-Fi, restart, connection and send tokens must not silently
be reclassified as ordinary command information when typed APIs are off.
No new configuration macro or public layout change is required.

Native GCC 14.2 / Clang 17, x86-64, `-Os`, function/data sections and
`--gc-sections`, roots init/start/recover/process, identical switches:
WIFI=TCP=CUSTOM_AT=DEFAULT_COMMAND_TABLE=0 (other switches default).
The linked GNU size text column (including host ELF overhead) changes
24866 -> 23216 B (GCC) and 24080 -> 22468 B (Clang); data/BSS unchanged.
Both compiler symbol inventories omit parser_ipd_step and binary_commit
in the new text-only executable. Default and server-enabled control
builds have unchanged linked size. This is native evidence, not ARM Flash.
Focused strict C11 ASan/UBSan tests cover dispatch/partition/response and
other framing primitives across five configurations per compiler, plus
bootstrap, READY and URC in default and text-only builds. Disabled
passive primitive tests explicitly skip. Full CI and HIL remain separate.

P1-04 host [48251787763](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48251787763)
and ARM [48251787786](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48251787786)
CI passed. Minimal core linked Flash with GC is 17604 -> 16612 B
(15932 -> 15612 B with LTO); other presets and static RAM are unchanged.

#### Shared send qualification (P1-05)

Admission and execution now share unique open-link resolution and transport
qualification, including the same fixed-peer UDP capability predicate used
by RX. Admission still distinguishes stream/datagram APIs; execution still
compares the captured session and generation on every step. No pointer is
cached across steps. Server proof, cancellation, deadline, and mailbox rules
are unchanged. Token boundary checks are shared within transaction execution;
TX additionally requires the entire retained RX chunk to be drained.
No new switches or public layout changes.

Native GCC 14.2 / Clang 17, x86-64, -Os, freestanding, function/data
sections and --gc-sections, target_report preset roots and switches, empty
host main (not runnable firmware). GNU size text column before -> after:

| Preset | GCC (B) | Clang (B) |
| --- | ---: | ---: |
| Minimal core | 25436 -> 25434 | 24491 -> 24491 |
| Default | 52993 -> 52696 | 52374 -> 52007 |
| SoftAP server | 53689 -> 53469 | 52943 -> 52500 |
| Full switches | 74805 -> 74464 | 73942 -> 73373 |

Data/BSS unchanged. Focused strict C11 ASan/UBSan: 90 test executable
runs across seven configurations per compiler pass (conditional skips
included); API audit passes nine configurations. Tests cover duplicate
open links, closed records, invalid identity/capability and retained RX.
Host CI [48254275041](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48254275041)
and ARM CI [48254274899](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48254274899)
passed for `6370a08`. With -Os / section GC, Flash (B) before -> after:
minimal 16612 -> 16604, default 36064 -> 35856, SoftAP 36396 -> 36232,
TCP client 31872 -> 31664, full 50212 -> 49880. With LTO, minimal grows
56 B while SoftAP saves 232 B. Static RAM unchanged; no WCET or HIL claim.

#### Software reset isolation (P1-06A)

`ESP8266_ENABLE_SOFTWARE_RESET` defaults to 1 for compatibility. Set to 0
when the product uses only physical recovery (RESET, EN or power cycle),
or clean attach without recovery. Remove SOFTWARE from the runtime recovery
method list: init rejects disabled methods with INVALID_CONFIG before any
backend callback. A selected software method injected into the executor
is rejected as UNSUPPORTED. No software-reset boot proof is accepted in
this build. Physical recovery, old-TX retirement, boot qualification,
AT/GMR identity checks and manual/automatic physical recovery remain.
This is a build-only switch; no public layout or feature-mask change.
Raw AT, command builder, and optional port interface remain independent.
It does not authorize raw AT+RST on an untrusted stream. Keep a usable
physical method if recovery from a lost stream is required.

Native x86-64, GCC 14.2 / Clang 17, -Os, function/data sections and
--gc-sections, identical SoftAP target_report API roots and switches
except SOFTWARE_RESET: GNU size text 53469 -> 51974 B (GCC),
52500 -> 50915 B (Clang), data/BSS unchanged. Existing target presets keep
SOFTWARE_RESET=1; softap_server_no_software_reset is an isolated control.
Focused strict C11 ASan/UBSan tests cover both switch states, including
physical recovery with AUTO_RECOVERY=1; disabled policies rejected before
callbacks, software-only symbols absent, invalid switch value rejected.
Host CI [48255719388](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48255719388)
and ARM CI [48255719383](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48255719383)
passed for `1d3e7b7`. SoftAP server, software reset ON -> OFF: 36232 ->
35056 B GC, 35328 -> 34020 B GC+LTO; static fixture RAM 12288 B unchanged.
Other established presets unchanged. No target execution or HIL claim.

#### Power-cycle isolation (P1-06B)

`ESP8266_ENABLE_POWER_CYCLE` defaults to 1. Set to 0 if the board does
not use supply cycling; remove POWER_CYCLE from the runtime method list.
Initialization rejects disabled methods (including mixed lists) before
any callback. The physical selector, actuator dispatch and power-settle
phases/deadline are compiled out; injected disabled methods are rejected
by retirement, physical execution and boot qualification. RESET/EN share
the existing state machine and remain available; their hold, old-TX/RX
retirement, boot and retry proof are unchanged. Public enum values, port
capability validation, layout and feature mask are unchanged. Software
reset and auto recovery remain independent. Keep an appropriate physical
method for recovering an untrusted UART stream.

Native GCC 14.2 / Clang 17, x86-64, -Os, function/data sections and
--gc-sections, identical SoftAP target_report roots and switches:

| Software reset | Power cycle | GCC text (B) | Clang text (B) |
| --- | --- | ---: | ---: |
| ON | ON | 53469 | 52500 |
| ON | OFF | 53269 | 52369 |
| OFF | ON | 51974 | 50915 |
| OFF | OFF | 51761 | 50784 |

Data/BSS unchanged. Existing presets keep POWER_CYCLE=1; two isolated
controls measure the off switch alone and with software reset off.
Focused strict C11 ASan/UBSan: 46 executable runs across both compilers,
power cycle ON/OFF and OFF with software reset OFF and auto recovery ON.
Disabled-only and mixed policies are rejected atomically; synthetic
invalid phases and disabled methods cannot call the backend. Invalid
numeric switch rejected. Host CI [48260420336](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48260420336)
and ARM CI [48260420494](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48260420494)
passed for `323b611`. SoftAP linked Flash (B), with identical roots:

| Software reset | Power cycle | GC | GC+LTO |
| --- | --- | ---: | ---: |
| ON | ON | 36232 | 35328 |
| ON | OFF | 36156 | 35216 |
| OFF | ON | 35056 | 34020 |
| OFF | OFF | 34984 | 33720 |

Static fixture RAM 12288 B unchanged. RESET and EN retain their common
executor. No target execution or HIL claim.

#### Shared server RX arena (P1-07)

`ESP8266_ENABLE_SERVER_SHARED_RX` defaults to 0; requires TCP_SERVER and
compiled linear or ring storage. Enable it and set TCP_CLIENT=0 to allow
one initial RX descriptor for multiple connection records. An instance
selecting this policy must enable TCP_SERVER and must not enable UDP,
TLS, PASSIVE_RX or CUSTOM_AT. Keep all firmware link records and use
max_connections=1. Ordinary per-slot initialization remains supported.
Shared RX cannot be rebound through configure_rx. Init and qualified
session publication assign the one descriptor to every record, without
clearing the caller's payload memory. Admission refuses a new identity
while any previous socket owns an incomplete frame or unread data;
a conflicting CONNECT invalidates network trust without changing any
record or overwriting data. Read closed data promptly; this mode is not
transparent reconnect. See [TCP server integration](docs/TCP_SERVER_GUIDE.md).

Native GCC 14.2 / Clang 17, x86-64, -Os, function/data sections and
--gc-sections; target_report SoftAP API and fixture roots, host main.
Identical enabled switches in the two shared-control rows; the only
storage difference is bench_payload[5][2048] versus [1][2048].

| Fixture | GCC text / bss (B) | Clang text / bss (B) | Payload (B) |
| --- | ---: | ---: | ---: |
| Shared policy off, five buffers | 53418 / 13080 | 52351 / 13040 | 10240 |
| Shared policy on, five buffers | 53708 / 13080 | 52612 / 13040 | 10240 |
| Shared policy on, one buffer | 53708 / 4888 | 52612 / 4848 | 2048 |

Data unchanged (1232 B GCC, 1320 B Clang). The native fixture BSS saving
is exactly 8192 B; the enabled guard costs 290 / 261 B linked text.
Fixture roots measure static storage, not a bootable application. The
ARM inventory now checks the actual sized payload symbol; no ARM result
for this increment yet. The earlier 12288 B target fixture would have
4096 B with only the payload array reduced, before measuring any other
section effects. Do not equate this with full firmware RAM or stack.

Focused strict C11 ASan/UBSan: 70 executable runs across five configurations
per compiler (conditional skips included), with shared linear, ring and
mixed compiled features. Public bootstrap tests exercise all five IDs,
partial read, ring wrap, send, close, stale identity, same/different-ID
unread conflicts, second open and recovery to a fresh session. Init rejects
unsupported shared configurations before callbacks. Feature and API audits
pass twelve configurations; six invalid-switch probes reject. Host CI
[48264163922](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48264163922)
and target CI [48264163971](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48264163971)
passed for `35423a1`. With -Os/GC, shared guard off/on costs 36184/36404 B
Flash; LTO 35320/35496 B. The identical shared-enabled control with five
versus one payload buffer measures 12288/4096 B static RAM in both
variants, unchanged Flash. No target execution or HIL claim.

#### Compact profile rule resources (P2-01)

`ESP8266_ENABLE_COMPACT_PROFILE_RULES` defaults to 0; opt in to an
alternative immutable sparse table. Dense profiles remain accepted
when enabled. This switch adds two fields to `esp8266_profile_t` only
when enabled; rebuild every translation unit, including application
profile resources. No packed structs, heap, change in command IDs,
instance feature mask, or firmware identity/capability qualification.

```c
/* Illustrative subset only, not a qualified firmware profile. */
static const esp8266_compact_rule_t rules[] = {
    {ESP8266_CMD_CIPSERVER, ESP8266_AT_QUERY, {.supported = true}},
    {ESP8266_CMD_CIPSERVER, ESP8266_AT_SET,
        {.supported = true, .effects = ESP8266_AT_EFFECT_NETWORK}}
};
/* In the actual profile initializer: */
/* .compact_rules = rules, .compact_rule_count = sizeof(rules) / sizeof(rules[0]) */
```

Leave `rules`/`rule_count` zero when selecting the compact fields.
Order entries strictly by ID, then form; omit unsupported forms.
Init rejects duplicates, unsorted keys, out-of-range keys, unsupported
entries, invalid metadata, invalid pointer/count and mixed formats
before any backend callback. Lookup is O(log N), bounded by the stable
ID/form space; dense lookup remains O(1). The common lookup is used by
the builder, raw/typed admission, server planner and software reset.
Stem table priority, exact AT/GMR identity and runtime capability
checks are unchanged. Retain appropriate rule and stem resources for
all needed operations. Enabling the switch alone does not shrink dense
arrays. No claimed WCET improvement.

Native GCC 14.2 / Clang 17, x86-64, -Os, freestanding, function/data
sections, -fno-pie/-no-pie and --gc-sections. Same SoftAP API/fixture
roots plus an explicitly rooted synthetic six-form descriptor/table.
Dense rows end at CIPSTO (highest selected ID); this avoids charging
unused trailing rows to the dense baseline.

| Resource | Dense | Compact |
| --- | ---: | ---: |
| Rule table symbol (B) | 3440 | 144 |
| Profile descriptor symbol (B) | 96 | 112 |
| GCC linked text (B) | 57848 | 55297 |
| Clang linked text (B) | 56823 | 54250 |

Net linked text saving 2551/2573 B includes lookup and alignment costs;
data/BSS unchanged. With no profile fixture and switch off, P1-07 ->
P2-01 text 54304 -> 54296 B GCC and 53241 -> 53287 B Clang with these
same flags. Real products may have different rule counts, enum ABI and
link placement; do not treat these savings as measured Cortex-M0+ Flash.
ARM report adds two synthetic resource controls; existing presets still
exclude application profile resources. Focused strict C11 ASan/UBSan:
54 executable runs across both compilers, dense, compact and full
builds, including conditional skips. All ID/form builder comparisons,
init rejection, exact matching, software reset and server executor pass;
bootstrap typed paths also use compact rules when enabled. API and
feature audits pass 13 configurations. ARM syntax-only check passed;
full host [48268960509](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48268960509)
and ARM [48268960398](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48268960398)
linked CI passed for `cfa738d`. Dense -> compact Flash: 38320 -> 36656 B
GC, 37452 -> 35780 B GC+LTO; static RAM unchanged. Net GC saving 1664 B
includes 1960 B less read-only data and 296 B more code. No product
firmware or HIL claim.

#### Combined low-memory SoftAP server (P2-02)

Start with the explicit minimal SoftAP server switches listed above and
change only these four build switches (apply to every translation unit):

```c
#define ESP8266_ENABLE_SOFTWARE_RESET         0
#define ESP8266_ENABLE_POWER_CYCLE            0
#define ESP8266_ENABLE_SERVER_SHARED_RX       1
#define ESP8266_ENABLE_COMPACT_PROFILE_RULES  1
```

Keep TCP_CLIENT, PASSIVE_RX, CUSTOM_AT, DEFAULT_COMMAND_TABLE, UDP and
TLS off. Provide one immutable initial RX descriptor, five connection
records, max_connections=1, and an exact qualified compact profile with
all required stems and rules. Retain RESET or EN recovery with the
required TX/RX retirement and boot evidence; remove SOFTWARE and
POWER_CYCLE from the runtime method list. The one-arena policy is not
transparent reconnect while old data is unread. A 2048-byte payload
capacity is illustrative; size it for the actual workload. For ring
storage select RX_RING_BUFFER=1 and RX_LINEAR_BUFFER=0 instead.

The target inventory adds `softap_server_low_memory_control` and
`softap_server_low_memory`. Both use the same switches, API roots and
synthetic six-form profile resource; only BENCH_PAYLOAD_SLOTS differs
(5 vs 1). The existing `softap_server_dense_rules` is the matched
baseline with both recovery methods enabled and shared/compact off.
These are link inventories, not complete runnable application profiles.
Do not sum separate feature savings or compare against a fixture with
no rule resource as though it had the same contents.

Native GCC 14.2 / Clang 17, x86-64, -Os, freestanding, function/data
sections, -fno-pie/-no-pie and --gc-sections; same rooted APIs and
six-form rule contents. Measured linked GNU size columns (B):

| Preset | GCC text / bss | Clang text / bss |
| --- | ---: | ---: |
| Dense baseline | 57848 / 13080 | 56823 / 13040 |
| Low memory, five buffers | 53756 / 13080 | 52668 / 13040 |
| Low memory, one buffer | 53756 / 4888 | 52668 / 4848 |

Text saves 4092 B GCC / 4155 B Clang and BSS saves 8192 B in the
one-buffer build. Data unchanged (456 B GCC / 536 B Clang). The two
low-memory rows have identical text. No ARM saving is inferred from
these native measurements. Strict C11 ASan/UBSan focused matrix: 52
executable runs (including conditional skips) across GCC/Clang and
linear/ring with all four switches combined; shared RX public lifecycle,
compact/dense builder equivalence, physical recovery and profile
matching pass. Disabled software reset policy rejected. Four target
report unit tests pass; new preset tests check identical roots and
exact switch differences. Host [48277645079](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48277645079)
and ARM [48277645054](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48277645054)
CI passed for `a1d890d`. Matched ARM dense baseline versus low-memory:
38320 -> 35624 B Flash GC, 37452 -> 34308 B GC+LTO, 12288 -> 4096 B
static RAM. The five-buffer low-memory control has identical Flash.
No new core API, configuration switch or production preset is imposed.

#### Wi-Fi typed resource isolation (P2-03)

Reuse WIFI_STA, WIFI_AP and DNS guards for typed canonical stem
selection and the shared IPv4/MAC decoders. No new switch or public
layout change. Disabled typed stems are not selected, and the decoder
rejects an unavailable or mismatched observation rather than defaulting
to another interface. Both interfaces retain their exact query grammar.
CWDHCP remains common to STA/AP. Raw AT, profile tables, unsolicited
response classification and fault containment are unchanged.
See the [ESP-AT 2.3 ESP8266 Wi-Fi commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Wi-Fi_AT_Commands.html).

Native GCC 14.2 / Clang 17, x86-64, -Os, freestanding, function/data
sections, -fno-pie/-no-pie and --gc-sections. Same API/fixture roots
within each comparison; no synthetic profile resources in these rows.
The low-memory core uses all four P2-02 switch changes and one buffer.

| Preset | GCC text before -> after (B) | Clang text before -> after (B) |
| --- | ---: | ---: |
| SoftAP server | 54296 -> 54036 | 53287 -> 53166 |
| TCP client | 47959 -> 47695 | 46906 -> 46823 |
| Default | 54098 -> 53906 | 53224 -> 53173 |
| Full switches | 76737 -> 76680 | 75868 -> 76029 |
| Low-memory core | 53468 -> 53179 | 52412 -> 52291 |

Data/BSS unchanged. Full-switch Clang text increases 161 B; this is
a measured tradeoff, not a universal saving. No ARM saving inferred.
Source subtree and bootstrap test of the reconstructed local baseline
match the GitHub P2-02 tree/blob. Strict C11 ASan/UBSan bootstrap and
URC tests pass in seven configurations per compiler (28 executions):
default, typed STA, STA+DNS, dual+DNS+compact, SoftAP, combined
low-memory, Wi-Fi base without either interface. Added cross-interface
IPv4/MAC rejection cases exercise existing RX/TX budget partitions.
Object string checks verify disabled stems/prefixes in typed-only
builds, including typed STA with default table on. CI adds these
checks to its existing configurations. Host CI
[48280798631](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48280798631)
and ARM CI [48280798895](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48280798895)
passed for bde2a58. Low-memory Flash is 35380 B GC / 34060 B GC+LTO,
static RAM 4096 B. No HIL or runtime WCET claim.

#### Port and diagnostic isolation (P3-01)

No additional core switch is needed. Use the optional static port
archive or selective source list; direct object linking without GC
retains unused adapter code. IRQ and DMA depend on the buffered engine;
recovery decoration is independent.

The new tools/resources/port_link_audit.py verifies actual linked
symbols and GNU size totals for GCC and Clang, with five independent
diagnostic configurations per compiler and positive adapter controls.
Native x86-64 -Os with function/data sections: unused archive with or
without GC and unused direct objects with GC add zero text/data/BSS.
Without GC direct port objects add 8275/6879 B text (GCC/Clang).

| Diagnostics | GCC text increment (B) | Clang text increment (B) | Native handle increment (B) |
| --- | ---: | ---: | ---: |
| Statistics | 604 | 571 | 8 |
| Logging | 570 | 573 | 24 |
| Event queue | 1287 | 1378 | 48 |
| All | 2287 | 2249 | 80 |

Baseline linked text 53179/52291 B (GCC/Clang); native handle 1176 B.
Caller-owned adapter storage, counters, event records, callback code and
actual product profile are excluded. Largest compiled core frame in
the off inventory: server_execute_start, 560 B GCC (dynamic,bounded)
and 488 B Clang (static). Not a call-chain or target high-water bound.
Focused strict C11 ASan/UBSan diagnostics: 90 executable runs across
both compilers including conditional skips. Source and port subtree
hashes match bde2a58. CI adds both link audits and logging-only checks.
No core/API change. Host CI
[48284059432](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48284059432)
and ARM CI [48284059311](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48284059311)
passed for f97c956.

#### Server admission stack footprint (P3-02)

The executor now builds into its own zero-initialized private plan
rather than staging a second complete plan. The standalone planner
retains unchanged-output-on-error semantics. All preflight checks and
the clock sample precede state publication. Timeout resolution shares
the same policy but the parent preflight uses only transaction options,
not a complete command descriptor. No public layout, wire protocol,
heap allocation or persistent workspace increase. The otherwise unused
recovery boundary helper is also gated when all of its users are off.

Same low-memory switches, -Os, freestanding, function/data sections
and -fstack-usage. Measured compiler single frames and esp8266.c object
GNU size text column (B), before -> after:

| Compiler/target | Admission frame (B) | Object text (B) |
| --- | ---: | ---: |
| GCC 14.2 x86-64 | 560 -> 352 | 44284 -> 44185 |
| Clang 17 x86-64 | 488 -> 360 | 44725 -> 44655 |
| Clang 17 Cortex-M0+ Thumb | 440 -> 328 | 34789 -> 34789 |

GCC reports the optimized part.0 frame as dynamic,bounded and a separate
8 B wrapper; Clang reports static frames. These are compiler frame
records, not maximum call-chain stack. ARM Clang output is a cross-
compiled object, not linked ARM GCC Flash or a target execution.
Data/BSS unchanged. With all switches on the ARM Clang object text
increases 38 B while the admission frame falls 440 -> 328 B. The ARM
inventory now logs the twelve largest single frames in the low-memory
-Os/GC preset; all frame evidence remains in report.json.

Strict C11 ASan/UBSan focused matrix: 126 executable runs across six
configurations per compiler (conditional exclusions included): server,
compact, combined low-memory linear/ring, full and minimal. Client
send fixture is run only in client-enabled configurations; actual
server send remains covered by the server lifecycle tests. Eight new
late admission failures compare the complete fixture byte-for-byte
and reject any clock callback. Zero optional prompt/send timeout is
accepted for non-SEND commands. Minimal build initially exposed an
unused helper when software reset and all typed/raw users were off;
the new guard and minimal regression fix this. Source subtree and
executor test baseline match f97c956. ARM CI
[48286124795](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48286124795)
passed for fc2e31e: low-memory Flash 35320 B GC / 33992 B GC+LTO,
static RAM 4096 B, server_execute_start single GCC ARM frame 312 B.
Host CI was still running when this measurement was recorded.
No HIL or stack high-water claim.

#### Transaction admission stack footprint (P3-03)

Nine admission sites now use a private esp8266_admission_t containing
only the command and initial operation metadata, with existing feature
guards. After all fallible checks and the clock callback, initialize
the retained transaction context, stage bytes, reserve the mailbox,
publish the transaction ID, then notify. No callback during commit;
the serialized-owner and disjoint-storage contracts remain required.
No public layout, wire protocol, heap, or persistent workspace change.

Same P3-02 source and switches, -Os, freestanding, function/data
sections and -fstack-usage. Single compiler frames (B):

| Low-memory function | GCC 14.2 native | Clang 17 Cortex-M0+ |
| --- | ---: | ---: |
| disconnect | 416 -> 336 | 112 -> 112 |
| net_admit | inlined | 224 -> 160 |
| net_set_mode | 368 -> 288 | 280 -> 208 |
| process | 400 -> 320 | 72 -> 72 |
| server_schedule_child | inlined | 192 -> 128 |
| submit_admit_at | inlined | 48 -> 56 |

In the full ARM Clang configuration net_send falls 408 -> 264 B,
net_admit 320 -> 184 B and server_schedule_child 280 -> 144 B,
while submit_admit_at increases 72 -> 96 B. Compiler inlining differs;
these are not call-chain maxima. Low-memory esp8266.c object text
increases 130 B GCC native, 80 B Clang native and 60 B ARM Clang.
Full ARM Clang object text decreases 8 B. Data/BSS unchanged.
The modest text increase in low-memory builds is a deliberate
stack/code tradeoff; linked ARM GCC measurements remain pending.

Strict C11 ASan/UBSan focused matrix: 126 executable runs across six
configurations per compiler (conditional exclusions included):
server, compact, low-memory linear/ring, full and minimal. Client
send fixture only in client-enabled configurations. New tests verify
the clock observes pre-admission state, stale progress is reset at
commit, and invalid timeout rejection leaves fixture bytes and IDs
unchanged for both mode setters, send and disconnect. Existing
lifecycle, raw, typed Wi-Fi, passive and server-child tests retained.
Host CI [48288519349](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48288519349)
and ARM CI [48288519444](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48288519444)
passed for c433f67. Low-memory Flash 35320 -> 35388 B GC and
33992 -> 34064 B GC+LTO; static RAM remains 4096 B. GCC ARM single
frames: process 288 -> 224 B, disconnect 272 -> 208 B, send 256 ->
192 B, net_set_mode 240 -> 176 B. No target execution or WCET claim.

#### Direct core stack-chain inventory (P3-04)

Use the compiler-generated optimized Cortex-M0+ Thumb assembly and
its matching stack-usage records, not a source-level call graph:

```sh
python3 tools/resources/stack_chain_report.py --preset softap_server_low_memory
```

The inventory uses Clang, -Os, freestanding, function/data sections
and no LTO. It includes the five core translation units and the
existing target_report public API roots, not all application paths.
It matches every emitted function to a static frame, checks for
recursive direct calls and reports the longest sum of frames in the
extracted direct-call graph. Tail branches are charged as ordinary
calls; mutually exclusive paths are not pruned. External runtime
helpers and indirect branch sites are reported separately, not
assigned zero-stack guarantees. This is a conservative graph metric
for recognized direct calls, not a certified firmware stack bound.

Clang 17, identical low-memory switches and roots, P3-02 -> P3-03:

| API root | Direct core frame sum (B) before -> after |
| --- | ---: |
| wifi_configure_ap | 844 -> 780 |
| process | 600 -> 600 |
| server_start | 540 -> 540 |
| send | 564 -> 500 |
| disconnect | 412 -> 348 |
| set_receive_mode | 372 -> 300 |

The longest low-memory path is wifi_configure_ap -> wifi_admit ->
submit_prepare -> net_form -> submit_rule_valid -> build_rule
(288 + 224 + 128 + 64 + 32 + 44 = 780 B).
The process path peaks at 600 B in the direct graph through READY,
URC dispatch and shared server RX reuse. It reaches 13 functions
containing indirect branch sites; callbacks and EABI helper frames
must be budgeted separately. Standard SoftAP and full-switch direct
graph maxima are 752 and 820 B, respectively. All three native-hosted
ARM cross-compilation inventory runs and three synthetic graph tests
pass (165/167/224 emitted functions and 30/30/54 selected roots).
The tested core source subtree matches c433f67.

For hardware qualification, account for the actual linked toolchain,
application call chain, UART/backend callbacks, runtime helpers and
interrupt/RTOS exception stack; measure stack high-water under
worst-case exercised workloads with the product linker layout. Do
not use these figures alone to set a minimum stack allocation. LTO
and alternate compilers require separate evidence. No core, public
layout or new build switch change. Full CI for P3-04 pending.

#### Final hotspot review (P4-01)

Limit the final core change to the measured largest direct stack path:
Wi-Fi admission. Reuse the embedded command in its private admission
descriptor instead of keeping a second command descriptor live. The
existing prepare function supports exact self-assignment of that
command; validation, timeout resolution, clock ordering, credential
erasure, publication, profile qualification and wire syntax are
unchanged. No public layout, build switch, persistent RAM or heap
change. Do not remove bootstrap proof or server qualification to
reach a size target.

Same Clang 17 Cortex-M0+ non-LTO stack-chain method and roots as
P3-04. Values are direct graph frame sums, not a firmware bound:

| Configuration | wifi_admit frame (B) | wifi_configure_ap chain (B) | Largest root chain (B) |
| --- | ---: | ---: | ---: |
| Low-memory | 224 -> 168 | 780 -> 724 | 780 -> 724 |
| SoftAP server | 224 -> 168 | 752 -> 696 | 752 -> 696 |
| Full switches | 256 -> 192 | 820 -> 756 | 820 -> 792 |

No selected root chain increased. Full switches now peak at process
(792 B), which is unchanged; low-memory process stays 600 B. The
direct graph retains mutually exclusive branches and omits callback,
runtime and exception stack as documented above.

Matched -Os freestanding sectioned esp8266.c objects, GNU size text
column before -> after, low-memory: GCC 14.2 native 44315 -> 44295 B,
Clang 17 native 44735 -> 44702 B, Clang Cortex-M0+ 34849 -> 34841 B.
Data/BSS unchanged. Standard SoftAP and full-switch controls also
show small object text reductions in all three compiler/target
combinations. These are object sizes, not linked ARM GCC Flash.

Strict C11 ASan/UBSan focused matrix: 126 executable runs across six
configurations per compiler (conditional exclusions/skips included).
New AP rejection checks compare the complete fixture, ID and input
password for invalid timeout and insufficient command capacity.
Existing successful and failed wire cases and lifecycle tests pass.
Three stack graph inventories and three graph unit tests pass.
P3-04 Host [48290634959](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48290634959)
and ARM [48290634936](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48290634936)
CI passed. P4-01 Host [48291628308](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48291628308)
and ARM [48291628204](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48291628204)
were in progress at handoff.
End hotspot modifications here; no speculative structural redesign.
Proceed only to final regression, configuration/documentation freeze
and hardware handoff in P4-02.

#### Optimization freeze (P4-02)

P4-01 is the final core optimization. P4-02 records the configuration,
measurement evidence and hardware handoff without changing core, ports,
tests or build tools. See [hardware handoff](docs/HARDWARE_HANDOFF.md).
No further speculative optimization before hardware evidence. The
10-15 KiB driver/adapter target has not been achieved by this work.
The following candidate-change table and measurement gates preserve the
historical engineering rationale and open qualification work; they are
not additional authorized optimization stages.

| Priority | Candidate change | Required behavior |
| --- | --- | --- |
| P0 | Measure existing build switches and fix the protocol regression | Establish a reproducible minimal linked baseline before structural changes. |
| P1 | `ESP8266_ENABLE_TCP_CLIENT` (implemented, target CI passed) | Compile out outbound CIPSTART, remote-host validation, client reservation/URC and client-only response paths; keep shared send/read/close, accepted sockets and TCP server independent of the client. Audit both headers and implementations. |
| P1 | Passive decoder isolation implemented; independent active RX selection remains optional future work | Remove unused receive grammar/delivery paths and private state, but keep enough bounded framing/URC detection to reject unexpected wire modes safely. Server currently requires active RX and linear or ring storage. No passive-server support implied. |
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
prebound records for all five firmware-assigned link IDs even with server
limit one. The opt-in shared RX policy above permits one payload arena,
retaining session/generation identity and rejecting premature reuse; the
standard per-slot policy remains the default. This is RAM optimization
with a measured text cost, not a Flash saving. MBAP maximum ADU 260 B
does not bound arbitrary +IPD/TCP chunks: stream segmentation/coalescing,
backpressure, overflow and close ordering must be verified before reducing
buffers or adopting passive RX.

### Configuration contract and measurement gates (historical plan and open qualification)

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
