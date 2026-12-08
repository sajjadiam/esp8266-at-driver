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
