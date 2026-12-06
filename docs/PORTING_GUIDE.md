# Porting guide (design stage)

ESP-01 includes a host mock and executable infrastructure, not a target UART adapter. See [API contract](API.md) for callback semantics.

Application owns UART configuration, clock, board power, electrical level compatibility, boot strapping and ISR/DMA synchronization. Mandatory UART RX/TX and timebase suffice for normal operation on an explicitly established clean session. EN, RST, power, boot and flow control are optional. No fixed MCU or baud rate. 115200 8N1 is an example, not a default contract. For 8-bit binary data the UART configuration must preserve all octets; reject narrower data paths for binary features.

Backend can use interrupt, DMA, bounded polling or RTOS driver. Never wait for UART TC or a semaphore in callback. Use bounded copy-accept TX storage; preserve order and sticky errors. Ensure RX fault observation independent of byte availability. Application synchronizes ring indices and event capture with appropriate atomics or critical sections (volatile alone insufficient). DMA cache maintenance and memory accessibility are backend duties. Single owner calls driver APIs; ISR must not invoke core.

Board reset and EN are different electrical mechanisms from power cycling. ESP8266 flash boot requires board-correct strap levels (GPIO0 high, GPIO2 high, GPIO15 low); do not drive boot straps during normal operation. Consult actual module datasheet and [Espressif boot guide](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html). Boot ROM logs may use a different baud. Do not treat arbitrary startup bytes as AT text. Power supply, decoupling, rail discharge, reset pulse and stabilization timing require board-specific validation.

Record maximum owner service gap, UART framing and baud, RX and TX capacities, flow-control wiring, clocks, firmware GMR and enabled features. Analyze RX rate and service budget per architecture. With no flow control, active receive requires buffering and explicit loss reporting. No automatic retry of data after uncertain completion.

Future examples: UART-only, EN/reset, custom AT, Wi-Fi station, TCP client/server, multi-link. Add only when implemented and tested.

ESP-01 initialization requires caller-backed line/command workspaces and a nonzero timeout at most 0x7fffffff ms. Backend must support status-only read with NULL/zero, preserving queued bytes; `process()` does not yet drain the UART. Do not use this stage as a live module driver. Future hardware actions require separate proof of TX quiescence. Optional callbacks are declared and validated only.

## Physical recovery qualification (T08B/T08C1)

Physical reset/EN/power recovery requires declared TX quiescence, RX retirement and current boot qualification. The backend must keep the module inactive while retiring the old RX epoch, then qualify the new boot after release and settling. qualify_boot must establish normal command mode and clean command framing from actual provisioning and startup evidence; a ready token, empty UART queue or delay is insufficient. Persistent AT+SAVETRANSLINK configuration can select passthrough at startup. Do not send speculative AT or +++ to prove an unknown mode. No backend for a specific board is qualified yet. UART-only clean attach remains available when the application establishes its existing preconditions. See T08C1_REVIEW.md.
