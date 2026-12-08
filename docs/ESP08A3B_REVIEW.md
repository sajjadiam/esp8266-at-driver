# ESP-08A3B — Private setup executor

Baseline: 9ff95ba075a5d73afdc7f7f38b536981342111d8, CI #84 success. Setup admission remains internal and
requires explicit profile rules, active RX, pristine slots, normal multi-link,
and independently observable TX quiescence. It reserves four consecutive ID
positions by excluding other submissions until setup ends. The same clock
sample clips the child overall timeout and establishes its deadline. Process
schedules a child only after empty RX and retirement of old TX. Private child
results are consumed in terminal publication, not returned by take_result;
child IDs may still appear in diagnostic logs/statistics. No command-completed
event is generated for a private child. The setup operation is not public yet.

An immutable bounded plan is retained in server-enabled handle storage.
This increases the enabled handle footprint; no storage change in disabled
builds. Future resource review can compact it to encoded parameters.
A new listener is not claimed before the final timeout ACK. START arms
inbound ownership before wire exposure, and the existing stream parser can
route CONNECT and +IPD before OK. No automatic replay or rollback. The
private result is not a durable public mailbox and may be discarded on
session loss. Public cancellation and graceful stop integration are still
pending. Unrelated commands are blocked while inbound ownership remains;
accepted-link operations will be selectively authorized in the next step.

Tests use the real READY process with a synthetic profile and port, partial
RX/TX budgets, exact command text, early CONNECT/+IPD, ID exhaustion,
existing listener refusal, parent expiry and internal result consumption.
No physical HIL, built-in profile activation or public API support claimed.
Reference: [ESP-AT ESP8266 2.3 TCP/IP commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html).

## CI #85 corrective review

Full configuration GCC UBSan reported a null destination passed to memcpy
in the simulated UART read callback. A zero-capacity status probe is a valid
port operation, including when a partial RX chunk is retained. The mock now
returns zero progress before any copy and a dedicated regression checks that
probes neither consume nor reorder pending bytes. No production I/O contract,
compiler flags or sanitizer settings were changed. Full-matrix confirmation
requires a new CI run; the earlier host jobs did not exercise the enabled
server executor path.
