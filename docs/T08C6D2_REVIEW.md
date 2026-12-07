# T08C6D2 — Bounded manual recovery retries

## Policy

Only explicit recovery admissions retry in this increment. Initial clean/controlled attach remains single-attempt, and automatic admission is not implemented. Require a started/reserved attempt below max_attempts, live overall deadline, empty mailbox, idle transaction, no synchronization, and physical control IDLE or DONE. Retry only TIMEOUT (phase timeout while overall deadline remains live), UART, DATA_LOSS, PARSER, PROTOCOL or SYNC_LOST. PORT, configuration, unsupported identity, resource/ID exhaustion and uncertain/held/settling actuator states fail closed. No software command replay. Choose next eligible physical method by one cyclic scan of the immutable method list, skipping software. Reuse a single physical method if no other eligible method exists. No extra attempt if backoff is greater than or equal to remaining overall time.

First attempt starts when a reset control is accepted/uncertain or software TX is exposed. Reserve subsequent attempt number on entering backoff, even if it is not later executed. Do not overwrite that number on actuator transitions. Preserve first causal fault and last-error distinction, original admission deadline, session, TX uncertainty, mailbox and application buffers. Quarantine parser and network/Wi-Fi observations. Restart physical, boot and probe phases; backend RX still requires physical epoch retirement. No user command replay. A prior accepted abort is not repeated for the same uncertain TX epoch; a later attempt can retire a new TX epoch after the old one was proven idle.

## Scheduler

Reuse physical_deadline_ms for retry backoff. esp8266_next_deadline includes backoff and admission deadline. During backoff has_pending ignores stale RX hints and reports only a due backoff/admission deadline. process services waiting with no RX, TX or hardware callback, even when called with nonzero budgets. On due backoff a separate step clears retry_wait; no actuator in that same step. Overall deadline wins. Time arithmetic uses existing modular half-range contracts. Backoff is not a guarantee of successful subsequent recovery.

## Tests

Extend test_bootstrap_process.c with eight repeat/rotate x zero/nonzero backoff x clock-origin scenarios, plus exhausted attempt count, inadequate remaining budget, port error, held actuator and initial attach no-retry guards. Extend test_software_reset.c with two end-to-end software-reset boot timeout -> physical fallback -> new session scenarios. Tests assert unchanged overall deadline, method ordering, no extra AT+RST, no I/O while waiting, preserved original fault, and generation commit only once. Synthetic backend; no real hardware or measured WCET. Handle layout changes, no new public API or macro. Existing CMake/CTest and run_tests.sh registration reused. CI for this change must still run. Sources: esp8266.h recovery config and API04, esp8266_port.h retirement/control contracts, existing T08A–T08C6D1 code.
