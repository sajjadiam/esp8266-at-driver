# Initial firmware compatibility matrix

Status: documentation evidence only, not implementation or HIL support. D = documented family capability, N = explicitly unavailable, ? = not verified for exact build. SDK version and exact build hash must be captured from AT+GMR and release artifact before enabling a profile. No actual module has been queried.

| Capability | ESP-AT ESP8266 2.3.0.0 | ESP-AT ESP8266 2.2.0.0 | NONOS-AT 1.7.x family |
| --- | --- | --- | --- |
| AT, GMR, RST | D | D | D (comparison) |
| SDK/build | ? | ? | ?; 1.7.4 binary listed |
| Wi-Fi STA/AP, TCP client, UDP | D | D | D (comparison) |
| TCP server, multi-link | D | D | D (comparison) |
| SSL client | D, deferred | D, deferred | D (comparison), deferred |
| SSL server | N | N | N |
| Active +IPD | D | D | D (family) |
| Passive receive commands | D | D | D (family); exact grammar ? |
| Passive UDP semantics | D, loss possible | D, loss possible | ? |
| CIPRECVDATA response | comma-based grammar, endpoint option | exact grammar to verify | different from ESP-AT; exact grammar ? |
| Normal CIPSEND max | 2048 documented | ? | ? |
| Multi-link IDs | 0..4 documented | ? | ? |
| UART configuration | UART_CUR, UART_DEF | UART_CUR, UART_DEF | D (comparison), verify |
| Flash persistence | command-specific and SYSSTORE | command-specific, verify | CUR/DEF variants, verify |
| Driver implementation / HIL | profile-gated host implementation; no HIL | candidate profile; no HIL | candidate only; no HIL |

See [command coverage](COMMAND_COVERAGE.md) for current driver implementation status. First implementation target is 2.3.0.0 ESP8266; 2.2.0.0 and NONOS are candidates only. UNKNOWN must not inherit feature masks. Explicit profile selection and GMR identification must be checked against actual firmware and supported configuration; identity alone does not establish feature availability or grammar state.

## TCP server driver scope (ESP-08)

Only the ESP-AT 2.3 grammar is admitted by the current TCP server planner.
The documented capability of other firmware families is not implementation
support. A matching application-provided profile must authorize the
server command rules and the complete firmware link-ID range; a compiled
command stem is insufficient. See [TCP server integration](TCP_SERVER_GUIDE.md).
No actual firmware identity or HIL trace has been qualified.

## Parsing and transport notes

For the primary target, active +IPD has single/multiple-link variants and optional remote endpoint; passive notification carries pending length without inline binary body. CIPRECVDATA includes actual length and optional endpoint before data. Parse according to negotiated mode and grammar, not delimiter scanning inside arbitrary bytes. Passive socket window defaults to 5760 bytes for ESP8266 per guide; TCP/SSL backpressure and UDP loss on full window differ. Passive close notifications can be deferred until data drained or link closed; do not infer closure from missing URC. CIPSEND uses command, prompt, exact binary length, send outcome; do not use CIPSENDEX as equivalent binary transport. The documented send limit is not a host RX buffer size. Firmware may emit ready, busy messages, Wi-Fi and link URCs independently.

AT+UART_DEF persists; UART_CUR is current configuration. Other commands can persist depending on command and SYSSTORE; do not assume setting SYSSTORE controls every command. No persistent changes without explicit policy; profile must enumerate affected commands. Reconfiguration timing requires real trace validation.

ESP8266/ESP8285 1 MB builds have distinct distribution constraints in official binary list. Module name alone does not identify flash size, UART routing, or AT features. ESP-01/01S/07/07S/12E/12F/12S/WROOM-02/custom are candidate boards, none qualified. Legacy NONOS instruction-set exact edition and module-specific restrictions remain research gates.

## ESP-AT 2.3 response ownership audit (2026-12-09)

Scope: normal-mode ESP8266, typed SoftAP/TCP server, active RX, plus
shared send and parser paths. This is a source comparison, not proof of
all wire variants on the actual 1 MB firmware. References 1–4 below
are pinned to ESP8266 2.3.0.0; the overview's report list is not an
exhaustive grammar or timing contract.

| Wire family | Owner / phase | State effect and out-of-context handling | Guard / regression |
| --- | --- | --- | --- |
| OK, ERROR | command WAIT_RESPONSE; OK before send prompt, ERROR in qualified send phase | candidate only; executor publishes; unexpected terminal faults | core; test_transaction, test_send |
| SEND OK, SEND FAIL | send WAIT_SEND_RESULT, full payload accepted | stack outcome, not peer delivery; unexpected phase faults | TCP/TLS/UDP; test_send |
| Recv decimal bytes | send WAIT_SEND_RESULT, once, exact payload count | pending only; no deadline renewal; invalid or unowned faults | TCP/TLS/UDP; test_response, test_send, test_server_executor |
| ready, restart warning | asynchronous restart; bootstrap has separate owner | READY session invalidated; never command success | core; test_urc, bootstrap tests |
| busy p..., legacy busy s... | busy report; not a valid new command completion | conservative protocol containment; no automatic retry; legacy spelling policy-gated | core; classifier and transaction tests |
| WIFI station reports | asynchronous station owner; typed join/leave also qualify evidence | update station/network certainty; not socket identity | Wi-Fi/network; test_urc and Wi-Fi tests |
| STA_CONNECTED, STA_DISCONNECTED, DIST_STA_IP | asynchronous SoftAP peer report; exact quoted fields | no local station/socket mutation; malformed faults | WIFI_AP; test_response, test_server_executor |
| [id,]CONNECT / CLOSED | qualified simple connection grammar; typed lifecycle or URC | identity and generation rules; unexpected IDs/modes fail closed | NETWORK; test_response, test_urc, server executor |
| Have decimal Connections | qualified owned possible/active listener, multiplexing known | count bounded by profile capacity; no census, link or terminal result; malformed/unowned faults | TCP_SERVER, 2.3; test_response, test_server_executor |
| Command echo | exact admitted text, once in WAIT_RESPONSE | no completion; repeat or wrong phase faults | core; executor tests |
| > | parser prompt only in qualified WAIT_PROMPT | enter PAYLOAD_TX; no binary/text ambiguity | TCP/TLS/UDP; test_send |
| +IPD header and binary | qualified receive grammar and current link | exact length; bytes never classified as lines; loss/overflow contained | NETWORK; parser, stream and server tests |
| Command-specific detail | exact typed observer/child, or bounded explicitly admitted raw response | no global ignore; unmatched typed evidence faults | per command; Wi-Fi/network/server tests |
| SEND Canceled | recognized, but no qualified cancellation wire contract | conservative fault/unknown; not safe retry or normal terminal | core; classifier |
| ERR CODE:0x plus eight hex digits | ESP-AT 2.3 WAIT_RESPONSE, one report before ERROR | exact category 01; staged diagnostic published only on qualified ERROR; duplicate, success or wrong phase faults | core; test_response, test_send |
| +LINK_CONN: detailed fields | alternate SYSMSG bit1 connection grammar | explicitly recognized as incompatible, never treated as generic command information in READY | NETWORK; test_response, test_send; detailed grammar unsupported |
| +QUITT, smartconfig, MQTT, BLE, Ethernet, certificate diagnostics | feature/profile-specific, outside current normal-mode server scope | no blanket ignore or new feature claims | unsupported/deferred |

SYSMSG bit1 selects detailed rather than simple connection reports.
The library does not currently prove SYSMSG settings on attach. Before
driver ownership, query AT+SYSMSG? and require bit1 clear for the simple
connection grammar. Do not silently issue a set command: SYSMSG can be
persisted when SYSSTORE=1. SYSLOG detail is supported only in READY
WAIT_RESPONSE (including pre-prompt CIPSEND); actual post-prompt and
bootstrap diagnostic sequences are unqualified and fail closed. No
automatic persistent setting change is introduced by this audit. Have reports are informational only in an
owned listener context: the numeric field is checked against firmware
capacity, not interpreted as the number of tracked open host records.
The actual emission order and count interpretation require HIL.
Other gaps above remain explicit; do not claim complete firmware
coverage from the report list alone.

## Sources consulted (2026-12-05)

1. [ESP8266 ESP-AT v2.3.0.0 command overview and messages](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html)
2. [Basic AT commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Basic_AT_Commands.html)
3. [TCP/IP commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html)
4. [Wi-Fi commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Wi-Fi_AT_Commands.html)
5. [NONOS versus ESP-AT comparison](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/AT_Command_Set_Comparison.html)
6. [ESP8266 binary list](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Binary_Lists/ESP8266_AT_binaries.html)
7. [v2.2.0.0 TCP/IP commands](https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html)
8. [Legacy NONOS binary resources](https://www.espressif.com/en/taxonomy/term/799)
9. [ESP8266 boot mode selection](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html) (rolling HTML, not pinned; pin before hardware validation)

Additional required before qualification: exact legacy AT instruction-set revision, ESP8266EX datasheet, hardware design guidelines and module datasheets, firmware artifact hash and GMR transcript. No ESP32-only syntax adopted as ESP8266 evidence.
