# ESP-03 T08C6C — Software reset execution

Baseline d027c3a7ab99a3ce9991a7b0760dab2384b7de33, regression CI run 47778625659 completed successfully.

## Admission and backend contract

Software reset is eligible only from an admitted synchronized READY session with retired TX, clean text boundary and a qualified exact AT+RST execute rule. Require independent TX retirement, boot qualification, and the new ESP8266_HW_SOFTWARE_RESET_EPOCH capability (bit 11) with prepare_software_reset callback. A software-only policy can still be configured without these capabilities, but recovery admission rejects the method. Controlled initial attachment never uses software reset. No reset in unknown or passthrough mode.

The backend arms a fresh boot observation epoch before the first byte is offered, without destructive RX flush, TX or actuator action. It must not hide pending faults or stale command traffic. It preserves attributable new reset/boot evidence until qualify_boot proves a new boot and clean normal command boundary. TX retirement alone and OK/ready alone are insufficient. Physical recovery must invalidate abandoned software observation epochs in backend. This is a new port contract, not an implemented board-specific backend.

## Execution

IDLE -> ARM -> TX -> RETIRE_TX -> DONE -> existing boot qualification -> AT/GMR -> exact profile match -> session commit. Revalidate profile and boundary. Before each TX step, require a positive-capacity empty RX read; zero budget observes faults only, BUSY defers. Reject any unexpected RX before full reset acceptance, including incremental echo (disable echo for partial reset TX). Send fixed eight-byte AT+RST CR/LF via the existing non-transaction-owned TX pump; track accepted prefix and uncertainty even on errors. No public mailbox, replay or retry. Once complete acceptance occurs, parser becomes LOST and boot callback owns attributable reset/boot traffic. Do not flush RX after TX. Independent idle query must succeed before boot qualification. Backend callbacks are nonblocking and independently bounded; their internal boot-evidence work is not counted as public RX-copy bytes.

Use existing physical_deadline_ms for the shared reset preparation/TX/retirement guard (tx_ms) and then boot_ms; overall recovery deadline never extends. Check deadlines before/after I/O. Scheduler includes active software guards. Physical actuator state remains independent. Fault containment stops further work; no fallback or abort here.

## Tests

test_software_reset.c defines 64 synthetic public clean attach -> READY -> software reset -> fresh READY sequences (8 TX budgets x 4 RX budgets x 2 clock origins), plus BUSY, zero budget, stale RX, sticky RX fault, preparation failure, partial TX error, deadline overrun and missing boot evidence. Init tests cover all 4096 hardware masks and missing callback; recovery admission tests cover missing capabilities. Registered in CMake and run_tests.sh. These are authored scenarios, not confirmed passes until CI completes. No real boot evidence, HIL, target stack or measured WCET. No new public function or build macro. Handle and port layout change; recompile all translation units and adapt backend initializers. Retry/abort policy and automatic recovery remain separate.

Reference: existing API04 and T08C1/T08C2/T08C6A contracts; Espressif ESP8266 Basic AT Commands (AT+RST): https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/Basic_AT_Commands.html
