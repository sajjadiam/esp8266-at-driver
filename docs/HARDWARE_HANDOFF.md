# Hardware qualification handoff (P4-02)

Status (2026-12-12): selected core software-validated and scoped external
single-client SoftAP/TCP HIL PASS; not a production-qualified release.
See [actual HIL configuration and results](HIL_VALIDATION_2026-12-12.md). Selected core snapshot:
[3336f192a446c5a0fd07d2357970ad6b3bf130a2](https://github.com/sajjadiam/esp8266-at-driver/commit/3336f192a446c5a0fd07d2357970ad6b3bf130a2).
[Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462285)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462300)
completed successfully, including GCC/Clang sanitizer tests, lifecycle and
feature/API matrix, direct-core stack inventory and linked target resources.
Use this exact checkout for board regression, or a separately verified
documentation-only descendant with identical build inputs. Record the
full SHA. Clean-rebuild all translation units: private/public structure
layouts and optional feature fields changed since the board baseline.
Freeze speculative core optimization until new board evidence. No
external Motor Driver modifications or production release are authorized.

The earlier owner-reported dd308077 baseline and CIPSEND receipt issue
below are historical. The selected core 3336f19 (vendored as ed9b03b)
passed the observed echo-policy A/B endurance and scoped containment/
manual recovery trials. The 10,000-exchange gates are closed for those
configurations. Windows DHCP/ARP root cause, typed DHCP diagnostics,
final product resource/stack measurements and broader hardware/release gates remain open. The isolated Modbus TCP follow-up passed on repeat with an earlier unresolved UART integrity failure; see [updated HIL evidence](HIL_VALIDATION_2026-12-12.md#modbus-tcp-follow-up--2026-12-13).

## Hardware follow-up: CIPSEND receipt (2026-12-09)

Owner-reported hardware evidence on ab5e038: SoftAP URC regression passed
with a phone; DHCP assigned 192.168.4.2, TCP accept/close/reconnect and
10-byte RX passed. Windows DHCP/ARP remains a separate unresolved issue.
The first echo attempt reached CIPSEND prompt and accepted all 10 payload
bytes, then faulted on the valid line `Recv 10 bytes`. No SEND OK was
observed before the fault; remote delivery is unproven.

P0 recognizes the bounded decimal receipt in send-enabled builds and
accepts it once only in WAIT_SEND_RESULT after all admitted payload bytes
were accepted. It does not publish a result or extend deadlines; SEND OK
remains the stack acceptance indicator and does not prove remote delivery.
Receipt is optional for success; mandatory reporting across supported
firmware has not been established. API signatures are unchanged; private
transaction storage gains one flag. Rebuild all translation units.
Host/ARM CI and physical echo must be checked on the corrective revision.
The follow-up host cases replay the ten-byte CIPSEND shape with a synthetic
link ID, optional receipt, SEND FAIL, interleaved active RX and SoftAP URCs,
malformed/duplicate/mismatched receipts, idle/pre-command ownership and
missing terminal timeout with no replay. These are simulations, not HIL.

## Software evidence and remaining gates

| Evidence | Status at documentation freeze |
| --- | --- |
| P3-02 host / ARM | [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48286124754) / [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48286124795) |
| P3-03 host / ARM | [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48288519349) / [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48288519444) |
| P3-04 host / ARM | [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48290634959) / [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48290634936) |
| P4-01 candidate host / ARM | [Pending](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48291628308) / [Pending](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48291628204) |
| Selected core 3336f19 host / ARM | [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462285) / [PASS](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462300) |
| Actual board TCP connection, binary traffic | PASS on selected candidate, scoped single-client bench; [HIL report](HIL_VALIDATION_2026-12-12.md) |
| Product Flash/RAM, stack high-water, service latency | Open |
| Production release / tag | Not authorized |

Check current workflow conclusions for the exact checkout before
declaring software qualification complete. Do not treat successful
older CI as a substitute. The [release checklist](RELEASE_CHECKLIST.md)
remains authoritative for the release gates.

## Firmware notification preflight

Before attaching the driver, record the result of AT+SYSMSG? (bit1 must
be clear for simple connection notifications) and AT+SYSLOG? using the
existing external diagnostic path. Do not issue AT commands concurrently
with an owned driver session. SYSMSG can persist under SYSSTORE=1; this
library does not change it automatically. SYSLOG error detail is optional
and is accepted only before a qualified command ERROR in READY. Actual
post-prompt and bootstrap diagnostic sequences still require evidence.

## Build configurations

The variants below are recommended control configurations, not the exact
final tested profile. The actual HIL used compact rules, shared linear RX,
DHCP diagnostics off, software reset/power cycle off, and manual EN recovery;
see the [tested configuration](HIL_VALIDATION_2026-12-12.md#tested-configuration).

Use [the configuration header](../src/esp8266_config.h) as the single
source of defaults. No new preset macro or ABI is imposed. Apply all
numeric definitions to core, ports and consumer translation units
and clean-rebuild when changing any. Do not define derived NETWORK.
Use the explicit [minimal typed SoftAP server configuration](../README.md#minimal-typed-softap-server-configuration)
as the base for both hardware test variants.

| Switch suffix (ESP8266_ENABLE_) | A: per-slot control | B: low memory |
| --- | ---: | ---: |
| WIFI, WIFI_AP, TCP, TCP_SERVER | 1 | 1 |
| WIFI_AP_DHCP_DIAGNOSTICS | 1 | 1 for diagnosis; 0 for final product comparison |
| RX_LINEAR_BUFFER, PROFILE_ESP_AT_2_3 | 1 | 1 |
| SERVER_SHARED_RX | 0 | 1 |
| COMPACT_PROFILE_RULES | 0 | 1 |
| SOFTWARE_RESET, POWER_CYCLE | 1 | 0 |
| TCP_CLIENT, WIFI_STA, WIFI_SCAN, UDP, TLS, PASSIVE_RX | 0 | 0 |
| CUSTOM_AT, DEFAULT_COMMAND_TABLE, RX_RING_BUFFER | 0 | 0 |
| STATISTICS, LOGGING, EVENT_QUEUE, AUTO_RECOVERY | 0 | 0 |

All other optional ENABLE switches are 0, as in the explicit base.
Keep DHCP diagnostics enabled for both initial board variants; after
network diagnosis, repeat the relevant regression with the product
switch disabled. The disabled build excludes the four typed diagnostic
APIs, not DHCP configuration itself. Clean-rebuild and record separate
resource accounting. Runtime feature mask must
match compiled and needed features; it does not enable excluded code.
Supply actual qualified profile identity, limits, capabilities, stems
and rules, not the six-form synthetic benchmark. Variant B requires
strictly sorted sparse rules, no duplicate keys or mixed dense/sparse
representations. See [server guide](TCP_SERVER_GUIDE.md).

For initial board regression use A with five records, five disjoint
2048-byte payload buffers and five initial RX descriptors. Retain the
existing board UART adapter and exact firmware. A is a suggested test
control, not a requirement to use software reset or supply cycling.
Configure only recovery methods supported by the actual hardware and
profile. Variant B retains five records, one immutable initial RX
descriptor and one 2048-byte arena. Set max_connections=1 in both.
In B, remove software reset and power-cycle methods from runtime
policy; provide supported RESET or EN recovery and TX/RX retirement.
Use linear RX first. Shared RX refuses premature reuse with unread
data; do not reduce buffer capacity before validating traffic and
service latency. Switch to B only after establishing the control
behavior; isolate one configuration change at a time if it regresses.

## Resource evidence

ARM GCC Cortex-M0+, -Os, function/data sections and GC+LTO. Values
are linked fixture section totals, not the MCU application binary.

| Matched fixture | GC Flash (B) | GC+LTO Flash (B) | Static RAM (B) |
| --- | ---: | ---: | ---: |
| P0 SoftAP (no profile fixture) | 37708 | 35940 | 12288 |
| P3-02 SoftAP (no profile fixture) | 35896 | 35004 | 12288 |
| P3-02 dense six-form control | 38024 | 37132 | 12288 |
| P3-02 combined low-memory six-form | 35320 | 33992 | 4096 |
| P3-03 combined low-memory six-form | 35388 | 34064 | 4096 |

Sources: [P0](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48090016858),
[P3-02](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48286124795),
[P3-03](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48288519444).
Compare like profile contents and root sets; do not add independent
savings or subtract a no-profile fixture from a profile-inclusive
fixture as if equivalent. P3-02 matched dense vs low-memory saves
3140 B Flash with LTO (8.46%) and 8192 B illustrative static RAM
(66.67%). The 10–15 KiB product incremental Flash objective is not
met by this evidence. Actual adapter, product profile, startup and
stack are excluded. P4-01 linked measurements remain pending at
freeze; inspect the candidate ARM run for its actual totals.

P4-01 local Clang Cortex-M0+ non-LTO direct-core graph metric:
maximum 724 B (low memory), 696 B (standard SoftAP), 792 B (full).
Low-memory process remains 600 B. These are not minimum stack
allocations: indirect calls, runtime helpers, ISR/exception stacking,
application frames and different compiler/LTO behavior must be
considered. Measure actual high-water under load and allow margin.

### P2 resource baseline (2026-12-10)

Revision 6d037ade1d4848eecc83e7eab7f72d31fed10398 includes the
response fixes and API refactoring. [ARM resource CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48505899889)
completed successfully. [Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48505899986)
passed GCC, Clang and feature matrix including the parameter audit.

| Fixture | -Os GC+LTO Flash (B) | Static RAM (B) |
| --- | ---: | ---: |
| softap_server | 36768 | 12296 |
| softap_server_low_memory | 35996 | 4104 |
| softap_server_shared_rx | 36956 | 4104 |
| tcp_client | 32256 | 12128 |
| full_switches | 50828 | 12776 |

This is the P2 comparison baseline, not a Keil/Motor Driver product
measurement. In the low-memory fixture with -Os GC (non-LTO), individual
GCC stack frames include server_execute_start 296 B, wifi_configure_ap
272 B, process 224 B and submit_prepare 120 B; these are not call-chain
bounds. Preserve fixture roots, profile content and compiler settings
for matched comparisons. No resource saving is claimed for a source
refactor until target CI has measured it.

### P2-01A measured trade-off and rollback (2026-12-10)

Revision 6172ebf4c090efda79e831985bed8ae1ad67f7e5 passed
[Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48507485897)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48507486100).

| Matched fixture | Baseline Flash (B) | P2-01A Flash (B) | Delta (B) |
| --- | ---: | ---: | ---: |
| softap_server | 36768 | 36760 | -8 |
| softap_server_low_memory | 35996 | 35988 | -8 |
| softap_server_shared_rx | 36956 | 36948 | -8 |
| tcp_client | 32256 | 32248 | -8 |
| full_switches | 50828 | 50864 | +36 |

All five static RAM totals are unchanged. The low-memory GCC -Os GC
non-LTO esp8266_send frame increased from 192 to 208 B;
submit_prepare remained 120 B. The Flash improvement is negligible
relative to the larger send frame and full-build regression. Restore
the baseline production admission implementation and retain P2-01A's
13 rejection regressions. The next candidate changes only workspace
span iteration to borrow descriptors instead of copying them, with
additional exact/partial alias checks. Its footprint is not yet measured.
Compare against 6d037ad to isolate that new change.

### P2-01B measured workspace candidate (2026-12-10)

Revision 9ad271d62293931dab05d367b351a3c91da8ba87 passed
[Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48510418297)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48510418177).

| Matched fixture | -Os GC+LTO Flash (B) | Delta vs 6d037ad (B) | Static RAM (B) |
| --- | ---: | ---: | ---: |
| softap_server | 36764 | -4 | 12296 |
| softap_server_low_memory | 35992 | -4 | 4104 |
| softap_server_shared_rx | 36952 | -4 | 4104 |
| tcp_client | 32252 | -4 | 12128 |
| full_switches | 50824 | -4 | 12776 |

The low-memory non-LTO GCC send frame is again 192 B, as at baseline.
The logged top-frame list no longer includes submit_prepare, but does
not establish its exact new size. No larger stack or aggregate stack
saving is inferred. Keep the simpler borrowed workspace descriptor
iteration; the measured Flash gain is only four bytes.

P2-01C removes the by-value probe failure helper and routes its eight
failure exits through one local epilogue. All clock reads, TX/RX calls,
phase checks, error precedence and I/O counts are preserved by design.
Additional AT/GMR regressions assert counts and phase isolation.
Measure against 9ad271d with identical compiler and fixture options;
no Flash or stack saving for this change is claimed before measurement.

### P2-01D READY fault convergence (2026-12-10)

Seventeen error exits in ready_execute now share one local fault
epilogue. Each retains the original status, source, clock observation
and (for RX faults only) UART fault flags. The ready_fault validation
and latch contracts remain unchanged; no deadline, parser or UART
service guard is removed. Standard executor tests additionally check
fault source, UART flags and transaction identity. Existing network,
server and send regressions remain enabled.

The preceding bootstrap candidate 7916876 passed host GCC and Clang;
its matrix and ARM resource results were still pending when this
candidate was prepared. Do not treat either candidate as a measured
resource improvement until matched ARM results are available.

### P2-01C measured bootstrap improvement (2026-12-10)

Revision 7916876c548813dfdbf9a9e907e643574b3ebf14 passed all
[Host CI jobs](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48526007763)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48526007862).

| Fixture | -Os GC+LTO Flash (B) | Delta vs 9ad271d (B) | Static RAM (B) |
| --- | ---: | ---: | ---: |
| softap_server | 36576 | -188 | 12296 |
| softap_server_low_memory | 35808 | -184 | 4104 |
| softap_server_shared_rx | 36768 | -184 | 4104 |
| tcp_client | 32072 | -180 | 12128 |
| full_switches | 50636 | -188 | 12776 |

The low-memory non-LTO GCC bootstrap_probe_step single frame decreased
from 160 to 120 B. Keep the bootstrap refactor. The READY candidate
070d624 passed GCC and Clang; its matrix and ARM measurement were still
in progress when P2-02A was prepared.

### P2-02A server admission staging

Keep a private, zero-initialized five-command plan rather than a full
temporary server state. Preserve the existing preflight order and error
precedence. Sample the clock before any publication; initialize every
server state member during the serialized non-failing commit, then
reserve the parent result/ID. Do not write live workspaces on rejection.
The existing eight atomic-rejection tests remain; the new successful
commit test checks the precommit clock observation, stale inactive state
reset, all five wire spans and their zero tails, and parent identity.
No static RAM reduction is expected from this change. Compare its
actual stack and Flash against 070d624 once target CI completes.

### P2-01D and P2-02A measured results (2026-12-10)

READY convergence revision 070d624 passed
[Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48527537555)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48527537495).
Server staging revision 80474dc passed
[Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48528515208)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48528515259).

Matched Cortex-M0+ GCC -Os GC+LTO section totals:

| Fixture | Baseline 6d037ad Flash (B) | READY 070d624 Flash (B) | Server 80474dc Flash (B) | Delta vs baseline (B) | Static RAM (B) |
| --- | ---: | ---: | ---: | ---: | ---: |
| softap_server | 36768 | 36400 | 36456 | -312 | 12296 |
| softap_server_low_memory | 35996 | 35656 | 35712 | -284 | 4104 |
| softap_server_shared_rx | 36956 | 36588 | 36644 | -312 | 4104 |
| tcp_client | 32256 | 31800 | 31800 | -456 | 12128 |
| full_switches | 50828 | 50716 | 50768 | -60 | 12776 |

READY convergence costs 80 B in full_switches relative to 7916876,
but saves 152-272 B in the other fixtures. Server staging costs 56 B
in the three SoftAP fixtures and 52 B in full_switches; it does not
change TCP-client Flash. Keep both: the target server benefits and the
server start low-memory non-LTO GCC single frame falls 296 -> 256 B.
Other logged frames include wifi_configure_ap 272 B and process 224 B.
No static RAM reduction or application high-water saving is inferred.

### P2-02B and final software gates

The ad02ffe AP candidate uses a 215-byte local command buffer (220 B
previously) and immutable admission metadata. The 64-byte hexadecimal
PSK branch does not escape; the maximum wire command is 216 B including
CRLF for 32 escaped SSID bytes and 63 escaped password bytes. Retain
private staging until admission succeeds; no credential writes to
live workspace on failure. New tests cover exact capacity, one-byte
short capacity, 64-byte nonhex rejection, ownership and cancellation.

Candidate [Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48532963135)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48532963113)
completed successfully, including GCC, Clang and lifecycle/feature/API
matrix jobs. ARM GCC 13.2.1, Cortex-M0+, -Os GC+LTO:

| Fixture | Baseline 6d037ad Flash (B) | Candidate ad02ffe Flash (B) | Delta vs 80474dc (B) | Delta vs baseline (B) | Static RAM (B) |
| --- | ---: | ---: | ---: | ---: | ---: |
| softap_server | 36768 | 36440 | -16 | -328 | 12296 |
| softap_server_low_memory | 35996 | 35696 | -16 | -300 | 4104 |
| softap_server_shared_rx | 36956 | 36628 | -16 | -328 | 4104 |
| tcp_client | 32256 | 31800 | 0 | -456 | 12128 |
| full_switches | 50828 | 50748 | -20 | -80 | 12776 |

The low-memory GCC -Os GC non-LTO wifi_configure_ap frame decreases
272 -> 256 B; server_execute_start remains 256 B, bootstrap_probe_step
120 B and process 224 B. No static RAM change in these fixtures.
Accept P2-02B and freeze the core source at ad02ffe. The low-memory
Flash reduction from this baseline is 0.83%; the earlier 10-15 KiB
product goal remains unproven and the fixture is not a product build.

### P2-03B direct-core stack evidence

Extracted from the successful baseline, server and candidate Host
matrix logs using the same Ubuntu Clang 21.1.8 Cortex-M0+ -Os
non-LTO graph method and low-memory preset (30 selected API roots):

| API root | 6d037ad (B) | 80474dc (B) | ad02ffe (B) |
| --- | ---: | ---: | ---: |
| wifi_configure_ap | 708 | 684 | 660 |
| process | 560 | 552 | 552 |
| server_start | 500 | 452 | 452 |
| send | 484 | 460 | 460 |

The largest selected root remains wifi_configure_ap, through
wifi_admit -> submit_prepare -> net_form -> submit_rule_valid ->
build_rule. Its graph sum falls 48 B (6.78%) versus baseline.
The process root has 14 reachable indirect-call functions and
three reachable external call targets. These are counts of distinct
reported sites/functions or targets, not execution frequencies.

The c8324f6 CI-only/documentation change adds persistent JSON
artifacts for softap_server, softap_server_low_memory and
full_switches. Its [Host CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48534358873)
and [ARM CI](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48534359503)
were still running at this update. Do not mark the new artifact
workflow or the two other graph inventories verified before checking
their actual results. The accepted ad02ffe source is unchanged.

The Clang non-LTO graph charges tail calls conservatively, retains
mutually exclusive branches and excludes runtime helper and callback
frames. Report unresolved edges separately; it is not a linked
GCC/ARMCLANG or application stack bound. Actual Keil MAP/AXF,
stack high-water and board regression remain open. No firmware
release or tag is authorized.

### Current measured candidate (2026-12-12)

The following supersedes earlier resource/freeze snapshots for current
qualification. ARM GCC Cortex-M0+, -Os GC+LTO, linked fixture totals
from [ARM job](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462300/job/150578693190).

| Fixture | Flash (B) | Static RAM (B) |
| --- | ---: | ---: |
| minimal_core | 17000 | 1288 |
| default | 36984 | 12112 |
| softap_server | 38724 | 12304 |
| softap_server_low_memory | 37924 | 4112 |
| softap_server_low_memory_no_dhcp_diagnostics | 36652 | 4096 |
| tcp_client | 32884 | 12096 |
| full_switches | 52792 | 12704 |

The product fixture is 956 B Flash above and 8 B static RAM below
the historical 35696/4104 B board-baseline fixture. Relative to the
38220/4144 B corrective low-memory fixture, the net recovery is
1568 B Flash and 48 B static RAM (including feature isolation).
These are not actual Keil application totals.

Clang Cortex-M0+ non-LTO direct-core graph from
[Host matrix job](https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48957462285/job/150578693175):

| API root | Low memory (B) | Low memory without DHCP diagnostics (B) |
| --- | ---: | ---: |
| wifi_configure_ap | 548 | 548 |
| process | 544 | 544 |
| server_start | 452 | 460 |
| send | 436 | 436 |

The inventory does not include ISR/exception, indirect callback or
runtime helper frames and is not an application stack bound. It may
include infeasible paths and does not model LTO. Measure actual
ARMCLANG/Keil high-water and service gaps before setting product stack
size. API/feature audit passed on the selected core, including parameter
audit and consumer link; physical operation and product ABI/build
compatibility still require verification.

## Ordered board regression

Preserve the previous bench identity and port evidence in the
[README](../README.md#external-hardware-test-evidence--2026-12-08).
The 2026-12-08 listener fault and 2026-12-09 receipt fault are
historical. Retest the corrected transport and command echo behavior
on the selected core. Preserve the commissioned firmware identity
and board UART adapter. Windows DHCP/ARP remains a separate unresolved
issue. Do not reflash or weaken parser guards to bypass either issue.

1. Record exact driver SHA, compiler/options, all switch values,
   MCU clock, UART settings, buffer capacities, recovery policy,
   ESP-AT artifact hash and full GMR identity. Disable motor output
   during isolated transport commissioning.
2. Capture raw timestamped TX/RX (including binary bytes and framing)
   and first-fault evidence from before bootstrap through listener
   start and attempted client connect. Keep credentials private;
   redact only share copies, preserving necessary framing evidence.
3. Verify physical attach, AT/GMR exact match, READY/synchronized,
   session identity and UART error/overflow counters.
4. Qualify volatile settings, AP mode, AP configuration and DHCP.
   With DHCP diagnostics enabled and before listener ownership, consume
   each matching result in order: CWDHCP?, CIPAP?, CIPAPMAC?, CWDHCPS?
   (only with AP DHCP known enabled), CWLIF. The DHCP state observation
   precedes IPv4/pool qualification because it can invalidate cached
   evidence. Record the actual AP IP/mask/MAC, pool and lease, and client
   association, address/mask, route, DHCP and ARP observations separately
   for phone and Windows. An empty/truncated CWLIF does not prove no
   associated stations. Do not issue these commands through a live
   listener. For Windows capture DHCP Discover/Offer/Request/ACK and
   ARP request/reply where observable; isolate static-IP control from
   DHCP testing and avoid IP conflicts. ICMP alone is not TCP evidence.
5. Qualify MUX, active RX, empty census and DINFO_OFF via the typed
   APIs. Consume each result and observe TX retirement. Start TCP
   listener on port 502, max_connections=1, idle timeout 60 s.
   Record the parent result and all child wire responses.
6. Connect from the host, verify accepted link ID/session/generation,
   and close. If fault occurs, stop the sequence, preserve first-fault
   record, transcript and host network observations. Do not blindly
   replay UNKNOWN results or use the historical LISTENING phase as
   proof of current listener state.
7. First replay the previous 10-byte echo. Record CIPSEND, prompt,
   all accepted TX bytes, optional Recv 10 bytes, SEND OK or error,
   terminal outcome, and independently compare host-received bytes.
   SEND OK alone does not establish remote delivery. Then exercise
   binary echo (including NUL/CR/LF), fragmented/coalesced traffic,
   partial reads, close/reconnect, stale identities, RX overflow and
   recovery. Test arbitrary observed firmware-assigned link IDs,
   not just 0.
8. Repeat for B, specifically unread-old-data/second-open conflicts
   and safe recovery. Run at least 10,000 sequential TCP request/echo
   exchanges on the final product configuration after the short
   regression passes. Use deterministic sequence IDs and binary
   payloads within configured capacity; compare complete received
   streams by length and bytes, independent of TCP segmentation.
   Count a success only after matching terminal completion and peer
   integrity verification. Record attempted/completed exchanges,
   mismatches, timeouts, resets, unexpected disconnects, maximum
   service gap, UART errors, RX and stack high-water and elapsed time.
   Stop the endurance run on the first unexpected error, preserve
   first-fault evidence and do not silently retry or reset the count.
   Acceptance requires 10,000 completed exchanges, zero unexpected
   faults/timeouts/disconnects and zero data mismatches. Exercise
   deliberate fault/recovery cases separately; do not mix them into
   the clean endurance counter.
9. Record complete linked MAP/ELF or MAP/AXF and section totals for A
   and B with the same compiler/linker flags, adapter and product
   workload. Measure incremental driver plus adapter against the
   common application baseline. Modbus MBAP and motor safety remain
   separate application qualification.

Do not mark unexecuted tests PASS. If any gate fails, provide the
exact transcript and measurements before corrective development.

## Evidence to return

- Exact checkout SHA and firmware GMR/artifact hash.
- Resolved feature macros, runtime features, build flags and MAP/AXF
  section accounting; separate library and adapter if possible.
- First fault status/source/state, session and transaction IDs,
  parser/transaction state, UART counters and timestamped raw RX/TX.
- Per-step PASS/FAIL/NOT TESTED, host IP/lease and TCP observations.
- Actual service budgets/gaps, throughput, stack and RX high-water.

Freeze is not a release claim. No new branch, version or release tag
is part of this handoff.
