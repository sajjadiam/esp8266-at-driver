# External hardware validation — STM32G0B1 / ESP-01S

Date: 2026-12-12. **PASS for the observed single-client SoftAP/TCP
engineering bench; not a production release.** This is owner-reported
hardware evidence, not a simulator result or independent laboratory
certification. Motor disconnected; no motor commands or Modbus in these tests.

## Provenance and reproducibility

- Qualified portable core [3336f19](https://github.com/sajjadiam/esp8266-at-driver/commit/3336f192a446c5a0fd07d2357970ad6b3bf130a2);
  vendored snapshot [ed9b03b](https://github.com/sajjadiam/esp8266-at-driver/commit/ed9b03b612feef6eeb9da15da429b539726f0a69).
  All 23 src blobs and LICENSE were compared by Git blob SHA between
  both upstream snapshots and the external [Motor Driver freeze](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/592672df6ec671ec14fbdae41812788d169ca3cc);
  24/24 match, no local core patch. Earlier stages used older core snapshots.
- Authoritative detailed procedures, owner logs and Watch/Memory evidence:
  [TEST_ESP8266 README at freeze](https://github.com/sajjadiam/stm32g0b1-motor-controller/blob/592672df6ec671ec14fbdae41812788d169ca3cc/firmware/MotorDriver/Tests/ESP8266/README.md). This report is the upstream
  summary; refer to that immutable record for individual run details.
  No raw screenshots, full local binary hashes or private credentials
  are archived here.
- Upstream [Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462285)
  and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462300)
  PASS on 3336f19. External six-target/RS485 ARM GCC compile-link smoke
  PASS on 7142108 (48962577843/48962577847), 6eca662
  (48982686927/48982686853), 57691a2 (48984131957/48984131924)
  and ee70036 (48986843468/48986843509). These are build checks, not HIL.
- Board target/source:
  [test_main.c](https://github.com/sajjadiam/stm32g0b1-motor-controller/blob/592672df6ec671ec14fbdae41812788d169ca3cc/firmware/MotorDriver/Tests/ESP8266/test_main.c),
  [Keil project](https://github.com/sajjadiam/stm32g0b1-motor-controller/blob/592672df6ec671ec14fbdae41812788d169ca3cc/firmware/MotorDriver/MDK-ARM/MotorDriver.uvprojx),
  [host scripts](https://github.com/sajjadiam/stm32g0b1-motor-controller/tree/592672df6ec671ec14fbdae41812788d169ca3cc/tests/host/ESP8266).
  No hardware changes or executable changes are made by this report.

## Tested configuration

| Item | Configuration |
| --- | --- |
| MCU / toolchain | STM32G0B1CBT6, Cortex-M0+, Keil Arm Compiler for Embedded 6.24 reported for earlier matched builds |
| Module | ESP-01S / ESP8266EX, 3.3 V, 26 MHz crystal, JEDEC EF4014, 1 MiB SPI flash |
| UART | USART3 PB8 TX/PB9 RX AF4 to ESP UART0 GPIO3 RX/GPIO1 TX; 115200 8N1, no flow control, PCLK 16 MHz, BRR 139 |
| EN / straps | PC13 open drain with external pull-up, GPIO0 high/released for normal flash boot; EN commanded low 200 ms |
| RX / TX owner | IRQ producer, 8192 B MCU RX ring, bounded 16-byte ISR/read service, single-byte TDR admission, TC-based retirement; no portable DMA/IRQ engine qualification |
| Core workspace | line 256 B, command 256 B, RX chunk 64 B; owner budget RX 64 / TX 32 / transitions 4 / events 0; reported maximum service gap 1 ms |
| TCP | SoftAP WPA2, channel 6, one station, one simultaneous client, port 502, normal multi-link active RX, CIPDINFO=0, requested CIPSTO=0 (disabled) |
| Storage | five link identity records, one 2048 B shared linear RX arena, invalidate on overflow, 256 B borrowed echo buffer |
| Trace / bridge | WIFI_TEST_TRACE=2, circular 512 entries (byte, direction, ms); WIFI_TEST_USB_BRIDGE=0 in final profile |
| Deadlines | TX 1000 ms, command/prompt/send-result/boot/frame 5000 ms, overall/recovery 10000 ms; TCP setup 20000 ms |
| Recovery | explicit ENABLE method only, one attempt, 200 ms hold; same handle, no automatic recovery, no software reset or actual power cycle |

Enabled target switches (prefix ESP8266_ENABLE_): WIFI, WIFI_AP, TCP,
TCP_SERVER, RX_LINEAR_BUFFER, PROFILE_ESP_AT_2_3,
COMPACT_PROFILE_RULES, SERVER_SHARED_RX. All other explicitly selected
optional feature switches in TEST_ESP8266 are zero, including STA/scan,
TCP_CLIENT, UDP, TLS, passive RX, RX ring/callback, TX copy/stream,
custom AT/default table, other profiles, statistics/log/event queue,
software reset/power cycle/auto recovery, UART reconfiguration, boot
management, persistent configuration, sleep, and WIFI_AP_DHCP_DIAGNOSTICS.
Use the linked project for the complete numeric definitions. Runtime
mask WIFI|WIFI_AP|TCP|TCP_SERVER|RX_LINEAR. All TUs must share definitions.
The final configuration enables verified ATE0; the echo-policy control
uses disable_command_echo=false (does not issue ATE1). Exact local
stack reservation after the suggested increase to 2048 B was not verified
by a new MAP; no measured stack high-water.

### Commissioned firmware

ESP-AT source 795c42d8f3ddb90544ade142433cec788711270c,
RTOS SDK c965e03d2b7418b085c394dc98c6a0d3371c2abd,
ESP8266_1MB, DOUT/40 MHz, UART0 TX1/RX3, no flow control or OTA.
[Build record](../tools/firmware/README.md), [CI 48068123756](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48068123756).
Expected candidate SHA256:
5c5a50efece7b8f12fe1e321eb0b5ef170adf6cddfd3205ba38a6174e03500d4.
Independent local candidate digest not supplied; full post-write 1 MiB
readback compared byte-identical with candidate before normal boot.

Exact GMR profile (185-byte initial wire response including echo/OK):

```text
AT version:2.3.0.0(2522d50 - ESP8266 - Aug 13 2025 08:41:04)
SDK version:v3.4-112-gc965e03d
compile time(795c42d8):Dec  8 2026 13:16:30
Bin version:2.3.0(ESP8266_1MB)
```

Original NONOS 1.7.4.0 AT/GMR, ROM download/SLIP sync and USB flash
bridge/readback passed earlier commissioning (README historical record).
Those are board/backend tests, not portable-core qualification.
No SYSMSG?/SYSLOG? readback or typed DHCP diagnostic API HIL is recorded.

## Procedure

Fresh boot, known normal AT provisioning/no saved passthrough, GPIO0
released; requests 1 -> state 9, 7 -> 24 (exact AT/GMR attach), 8 -> 27
(volatile SoftAP/DHCP), 9 -> 30 (TCP listener), 10 -> 30 (echo).
One Windows host or phone connected; normal host address 192.168.4.2
and AP 192.168.4.1. Earlier Windows DHCP/ARP failure was intermittent;
phone path worked, later Windows DHCP worked (owner report); root cause
not established. Do not equate AP IP/ICMP with application data integrity.

Host: Python stdlib script tcp_echo.py --count 100 then --count 10000,
same MCU boot within each policy; default 192.168.4.1:502, seed 8266,
5 s exchange timeout, payload lengths 1..260, split writes every
fourth exchange, one outstanding exchange and exact returned byte
comparison, no retries, final one-second quiet check. Split writes do
not establish actual TCP packet boundaries. Fault tests use fresh boots
and requests 1,7,8,9, with echo disabled for unread/overflow, request
11 for held-send interruptions and request 12 for external EN reset.
Preserve first fault and trace before resetting. For same-handle
recovery use request 13 after consuming failed result, without STM32
reset, then requests 8,9,10 and --count 10 in Session 2.

## HIL results

| Stage | Result and qualified scope |
| --- | --- |
| 2A–2I | Historical attach, SoftAP, DHCP, TCP accept/close/reconnect, ASCII and binary echo; initial SoftAP URC / CIPSEND receipt / premature send issues corrected; reported 180 s idle hold passed with timeout disabled. |
| 2J–2L | Compact profile/shared arena normal-operation A/B and trace-free functional trial passed on earlier revisions; size evidence below. |
| 2N–2O | Partial-command echo deadlock identified on earlier revision; corrected selected core passed configured echo-on endurance. Raw echo-on suffix not provided. |
| 2P | ATE0 policy enabled, qualified READY, 100 + 10000 exchanges PASS; raw bootstrap trace not supplied. |
| 2Q | Unread close/reconnect containment: 10 B old data retained, new identity refused, table invalid, server unknown; core READY/synchronized, bench stops. Raw arena confirms original 1234567890 intact. |
| 2R | TCP arena exactly 2048 B accepted; additional FF causes DATA_LOSS (13), NETWORK source, FAULT, synchronized=0, no UART errors/overflow. Raw link/first fault corroborated. Not UART-ring overflow. |
| 2S | RST and ordinary FIN during PAYLOAD_TX, ID 21, 128 B payload, accepted 1/confirmed 0, CONNECTION_LOST/UNKNOWN, no replay, first fault latched. RX trace 0,CLOSED CRLF for both. |
| 2T | WLAN interruption during held PAYLOAD_TX: station disassociation URC consumed; no false TCP closure or fault; SEND OK after hold means stack acceptance only. |
| 2U | External EN reset in PAYLOAD_TX: real UART framing/noise flags, DATA_LOSS, UNKNOWN, FAULT, invalid session network trust, no additional TX under bench gate. |
| 2V | Manual same-handle EN recovery, Session 1 -> 2, fault history preserved, AP/TCP rebuild, stale handle rejection, byte-exact new echo, close and listener ready. |

### Endurance (selected core)

| Metric | Echo policy false, 2O | Verified ATE0, 2P |
| --- | ---: | ---: |
| Preliminary exchanges | 100/100 | 100/100 |
| Preliminary verified B each direction | 9250 | 9250 |
| Endurance exchanges | 10000/10000 | 10000/10000 |
| Endurance verified B each direction | 1001230 | 1001230 |
| Elapsed s | 978.896 | 975.851 |
| Goodput B/s each direction | 1022.8 | 1026.0 |
| RTT min / p50 ms | 21.070 / 92.912 | 20.517 / 92.424 |
| RTT p95 / p99 ms | 171.074 / 198.224 | 172.458 / 196.891 |
| RTT max ms | 1478.599 | 1499.877 |
| MCU cumulative RX / confirmed TX B each | 1010480 | 1010480 |
| MCU echo chunks | 19050 | 19051 |
| BUSY deferrals / rejections | 9059 / 258660 | 8999 / 254338 |
| Core RX/TX B | 2168293 / 1326726 | 1852213 / 1326742 |
| Operational UART errors / RX overflow | 0 / 0 | 0 / 0 |
| RX high water / max service gap | 13 B / 1 ms | 10 B / 1 ms |

Both hosts and MCU counters pass, no timeout, mismatch, extra bytes,
pending echo or unexpected core fault reported. Two accepted/two closed
connections per policy. RX traffic fell 316080 B (14.58%) with ATE0;
goodput +0.31%, one run per policy is not statistical proof of speedup.
Stop-and-wait, not saturation/pipelining or CPU/stack measurement.
BUSY is unadmitted backpressure, not replay of accepted transactions.

### Fault and recovery measurements

- **2S**: 600 ms nominal hold after first payload byte; RST/FIN detected
  231/232 ms from hold start. FIN hold 74603, fault 74835, nominal
  end 75203, deadline 75602 ms. Both before timeout, zero UART faults.
- **2T**: Windows netsh disconnect requested 100.356 ms after sendall
  in first run, returned 118.491 ms later; host did not explicitly close
  socket. Hold 600 ms, completion 644 ms after hold start. Repeat:
  hold 200608, complete station-disconnect URC 200751, release 201208,
  finish 201251 ms. Trace 195 B includes 39 B URC, remaining 127 B
  payload and receipt/terminal bytes. Both accepted/confirmed 128 B,
  READY, synchronized, TCP open_count=1/closed_count=0. No CLOSED in
  retained repeat trace. No peer delivery or eventual TCP cleanup
  assertion; OS on-wire FIN/RST absence not independently verified.
- **2U**: first trial stopped early due to bench ISR-counter race, not
  upstream core fault. Bench fix [6eca662](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/6eca662fe50c370fe77e883bd546c97cb41e9fbe)
  defers application service but continues owner process until sticky
  faults are consumed. Repeat EN low 76309–76509, fault 76555 ms,
  46 ms after release, 754 ms before TX phase deadline. Flags 0x0C
  (FRAMING|NOISE), status DATA_LOSS, UART source, ID 21/session 1,
  accepted 1/confirmed 0/confirmed_valid=0, UNKNOWN. TX total 372
  unchanged; uart_fault_deferrals=1, network table invalid. This is
  transport containment, not explicit ready/restart detection or
  ungated reset detection. Electrical cause not independently scoped.
- **2V**: first attempt failed PORT after premature switch following
  51-byte ROM header; raw port phase=2/fault=3, flags NOISE. Bench fix
  [ee70036](https://github.com/sajjadiam/stm32g0b1-motor-controller/commit/ee700361a6e8bd02f6b6d1e8fd5e505ae696ecb3)
  requires complete ROM load/checksum evidence before baud switch,
  matching final csum, 10 ms quiet, RX idle/high and no sticky fault;
  115200 then requires exact ready and 100 ms clean boundary. Old RX
  epoch retired only while EN low. Repeat ROM 233 B, 3 load/3 checksum
  records, 0x99 checksum match, AT boot 9 B, ready=1, zero new faults.
  Admission 77744, EN low 77745, release 77945, ROM end 78055,
  switch 78065, boot qualified 78413, READY 78440 ms. Total 696 ms;
  AT/GMR/ATE0 bootstrap 27 ms/18 TX B. Session 1 -> 2, next ID 22
  preserved, old first fault valid=1/latched=0.
- Restored AP 5/5, TCP 11/11, old link 0/generation 1 reused in new
  session. Actual stale get/send both CONNECTION_LOST (19), stale
  transaction ID zero, UART TX 713 -> 713. Host 10/10 exchanges,
  232 B each direction, 17 MCU chunks, last ID 58, RTT min/p50/max
  23.260/86.349/112.233 ms, elapsed 1.761 s. Clean close,
  open_count=0, state 30/LISTENING. Physical RX/TX from recovery
  completion to final diagnostic 1967/390 -> 3412/1221, errors
  448 -> 448, overflow 0 -> 0. Core capability masks 0x0101202B.
  Watch TX delta displayed 18 instead of expected 849; raw RAM not
  supplied, suspected stale debugger view. Independent physical
  counters establish zero new operational errors and traffic progress.
  This is one successful recovery, not a reliability distribution.

Trace time is owner RX delivery/TX admission, not physical-wire time;
circular overwrite is not UART loss. Fault snapshots may freeze before
network enumeration. Read actual core state and raw RAM when Watch
is inconsistent. First fault historical state is not current state.

## Measured resource evidence (historical bench, not production)

| Build | Logical Flash B | Reserved RAM B |
| --- | ---: | ---: |
| Dense profile 2I | 58188 | 51408 |
| Compact 2J | 55828 | 51408 |
| Compact + shared RX 2K | 56076 | 43168 |
| Trace off 2L | 56044 | 18584 |
| Selected core 2O, trace mode 2 | 57176 | 21720 |

Earlier 2L MAP/AXF: load region 56048 B including padding;
five ESP core linked objects Code+RO 43112 B, handle 836 B,
stack reservation 1024 B, heap 512 B. Static path sum 1048 B is
not measured high-water or proof of overflow. Compact saves 2360 B
Flash in matched comparison; shared RX saves 8240 B RAM (8192 B arena
plus 48 B descriptors); trace removal saves 24584 B RAM.
These are whole bench or explicit object figures, not incremental
product Wi-Fi size. Later recovery diagnostics change footprint;
no final matched Keil MAP/AXF or product Flash/stack/CPU measurement.

## Remaining scope and integration rules

- Modbus TCP MBAP and product register map, integrated workload and
  resource optimization are next. No motor actuation was qualified.
- No proof of arbitrary concurrent/pipelined load, STA/client/TLS/UDP,
  passive RX, automatic/software/power recovery, other firmware images
  or optional portable UART backends. Repeated recovery, multi-module
  and temperature testing, stack high-water, CPU load and actual
  product Flash/RAM remain open.
- Windows DHCP/ARP root cause, independent Session 2 DHCP lease,
  notification preflight SYSMSG/SYSLOG and typed DHCP diagnostics
  remain unverified. Keep product stale-connection policy separate
  from bench CIPSTO=0. AP disassociation does not imply TCP close.
- Never replay UNKNOWN sends; SEND OK is stack acceptance, not remote
  application delivery. Retain borrowed data until result consumed,
  validate session/link/generation, and drain/discard old RX using
  documented APIs before reuse. Physical boot qualification is board
  and image-specific, not a universal timing guarantee.
- No release tag or product authorization. See [release checklist](RELEASE_CHECKLIST.md).

References: [ESP-AT 2.3 ESP8266 messages](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html),
[ESP-AT TCP/IP](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html),
[ESP8266 boot mode/log](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html),
[external detailed HIL record](https://github.com/sajjadiam/stm32g0b1-motor-controller/blob/592672df6ec671ec14fbdae41812788d169ca3cc/firmware/MotorDriver/Tests/ESP8266/README.md).

## Modbus TCP follow-up — 2026-12-13

Owner-reported external TEST_ESP8266 evidence at [consumer freeze](https://github.com/sajjadiam/stm32g0b1-motor-controller/blob/df214efa1a8289aa989015ab7d11e94bc4ba554c/firmware/MotorDriver/Tests/ESP8266/README.md).
The original December 12 report above remains the raw TCP/echo
qualification record. All 23 portable src blobs and LICENSE still
match selected vendored ed9b03b by Git blob SHA. No ESP core changes.
See [embmodbus HIL report](https://github.com/sajjadiam/embmodbus/blob/3634ed45aeb62b6a292498f22c2f21fe2d0027cf/docs/stm32g0-esp8266-tcp-hil-2026-12-13.md) for MBAP, model and adapter scope.
Same ESP-01S, ESP-AT 2.3.0.0, single-client SoftAP, USART3 115200 8N1,
8192 B UART ring, 2048 B shared TCP RX, trace mode 2, verified ATE0.
Bench request 14 selects Modbus instead of raw echo. Motor disconnected.

| Campaign | Result |
| --- | --- |
| FC03 probe | 1 exchange, request/response 12/11 B |
| Functional | 44/44, 2506/1475 B, 18 BUSY admission rejections |
| First endurance | FAIL at total request 1335, UART DATA_LOSS |
| Repeat endurance | 10044/10044, 427333/747946 B, 549.637 s |
| Invalid Protocol ID | Host + MCU containment PASS, ESP READY/synchronized |
| Invalid length and assembly timeout | Host silence PASS only, MCU counters not supplied |
| Reconnect | Host + adapter PASS, two connections, final generation 2/session 1 |

Repeat seed 20261207, 5089 reads, 4948 writes, seven expected
exceptions, 44 BUSY admission rejections, no abandoned responses,
no unexpected MBAP faults. Operational UART RX/TX=945174/922274 B,
errors/overflow=0, high-water 13 B, max observed service gap 1 ms.
RTT min/median/max 25.627/47.552/1447.682 ms. Clean close,
server listening, table valid, no latched first fault. This is
not saturation, a worst-case timing guarantee or simultaneous
transport qualification.

First failed run: ESP transaction 1355, WAIT_SEND_RESULT, first
fault 300779 ms (77 ms after transaction start), UART source,
DATA_LOSS=13, flags 0x0C FRAMING|NOISE, accepted 245 B,
confirmed 0, confirmed_valid=0, UNKNOWN. Core FAULT and
network table invalid. Adapter retains INFLIGHT slot, fences
and does not replay; 1334 completed out of 1335 admitted.
Raw retained trace verifies correct CIPSEND length and FC04 ADU
(TID 0x0537, address 9, quantity 118), no complete SEND OK.
105 unprocessed RX bytes are mostly garbled; no valid ready
in that interval. Wrong-baud reboot, supply and signal integrity
are hypotheses, not proven causes. Same seed passed on repeat
with no reported code or timeout changes. Prior failure remains
open, not fixed. Windows saved Wi-Fi profile deletion restored
DHCP after reset attempts failed; phone/other PC worked. Root
cause not established.

### Measured integrated bench resources

Armclang/armlink 6.24 MAP/AXF and owner Keil output: logical Flash
67108 B, actual LOAD 67112 B, reserved RAM 23576 B. Five ESP objects
44600 B Flash (esp8266.o 35405, transaction 3306, parser 2626,
response 2511, io 752). Zero core object static RAM is not zero
runtime RAM: owner handle 828 B, line/command/chunk 256/256/64 B,
link records 360 B, shared RX 2048 B, descriptor 12 B. Modbus core
2168 B Flash, bench adapter 2668 B Flash/1179 B RAM. Whole bench
not incremental product cost.

Stack reservation 1024 B; direct-call static frame sums from AXF
1124 B for AP configure and 1108 B for Modbus send path before
interrupt stacking or deeper calls. Reservation inadequate for
these paths; measured peak and complete bound not established.
No causal proof for UART failure. Product stack sizing and
watermark verification mandatory. Owner defers resource optimization
to clean main-target integration, not the historical test harness.
Keep UART fault reporting and no replay. No production authorization,
no source changes, no new HIL run by upstream. Existing raw TCP
HIL and this integrated workload are separate evidence.
