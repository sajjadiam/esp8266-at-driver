# ESP-03 T08C1 — Physical boot boundary qualification

Status: implementation of the physical pre-probe qualification primitive only; CI pending at creation. Based on T08B main edc432397f7c58507c59075fd33bbd07063e88fe.

## Evidence and design

- ESP-AT v2.3.0.0 ESP8266 documents the ready report as firmware-ready and persistence of AT+SAVETRANSLINK. A reset or a ready token does not demonstrate normal command mode. A byte scan for ready in an unqualified stream is unsafe.
- Add optional hardware capability ESP8266_HW_BOOT_QUALIFICATION (bit 10; mask 0x7ff), independent of the boot strap management build option. A configured physical recovery method requires this capability and callback in addition to TX quiescence and RX retirement. UART-only clean attachment and software-only admission retain their existing prerequisites.
- qualify_boot delegates board-specific startup observation and provisioning evidence to the application/backend. It must qualify the current epoch, not just detect a ready line. BUSY means evidence incomplete, OK proves firmware startup, normal AT mode and a clean command RX boundary; ERROR means failure, RX fault or ambiguous mode. No AT, escape sequence, reset, implicit persistent mutation or blocking is allowed. Board qualification can consume bounded boot-only traffic but must not silently erase faults or subsequent command-stream data. BUSY may reflect independently progressing boot observations; it never certifies a boundary.
- The portable core does not assert that a particular board can implement this contract; backend/HIL evidence is required. No generic boot log scanner or unsafe probing of an unknown passthrough stream is introduced.

## Execution

PHYSICAL_DONE -> BOOT_IDLE -> BOOT_WAIT -> BOOT_QUALIFIED (or BOOT_FAILED).
The first step arms the existing boot_ms interval on a fresh post-physical sample; the admission deadline remains unchanged. Reuse physical_deadline_ms because hold/settle and boot wait are mutually exclusive. next_deadline includes this guard only while recovering in PHYSICAL_DONE/BOOT_WAIT. At most one backend callback per invocation and zero clock calls. OK restores an empty TEXT context for bootstrap only; does not identify a firmware profile, synchronize, advance session_id, clear the root fault, or permit regular traffic. Caller must sample a fresh clock and observe RX faults before further work/TX; a callback can return after a pre-call deadline sample. On fatal errors invoke fault containment immediately. No implicit retries.

## Tests

test_boot_qualification.c uses the real driver primitive with a synthetic backend. Twelve sequences (3 physical methods x 2 admission owners x 2 clock origins), 96 boolean evidence combinations, ten guard groups plus NULL rejection. Includes boot/admission deadline precedence, wraparound, no renewal on BUSY, no callback before physical completion or while old TX is uncertain, callback failure, root fault retention and scheduler disarm after containment. Init enumerates all 2048 hardware masks; prior physical fixtures updated. CMake and run_tests.sh register the new test. CI runs the real compiler/sanitizer matrix; this document does not assert it passed before results exist.

## Compatibility and remaining work

Port and Handle layout change; recompile all translation units and update physical-recovery backend descriptors. No new public function or software configuration macro. Additional enum state and function pointer; ABI size not measured. No HIL or target link. Physical callback error maps to ERROR_PORT; detailed UART fault reporting remains via the backend's sticky fault mechanism; executor must preserve the causal observation when available. Boot qualification for software reset, AT/GMR execution, profile qualification, session commit and public process integration are not implemented here.

## References

- https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html
- https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/AT_Command_Set_Comparison.html
- https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
- Existing esp8266_start/recover, T08B_REVIEW.md and PORTING_GUIDE.md contracts.
