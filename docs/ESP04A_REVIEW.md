# ESP-04A — Qualified stream RX data plane

Baseline 954a37b8f68e408732937fb38bcd14aee9f87da7; T09 CI 47807174528 completed successfully.

## Routing

Enable active +IPD only for observed ESP-AT 2.2/2.3 grammar, current valid table, known CIPMUX/CIPRECVMODE/CIPDINFO=0, established active RX capability and TCP/TLS instance feature. Resolve exactly one current-session open connection with nonzero generation; retain its full identity for binary payload. Revalidate it at every bounded offer. Payload bytes are never classified as text. No TX in incomplete header/frame; absolute frame deadline unchanged. At most one bounded payload offer per step, limited by remaining RX budget, configured max_rx_chunk_size and frame remaining. No new allocation.

Passive +IPD notification updates (replaces) firmware_pending_rx_bytes, with no payload consumption, under explicit passive capability and configuration. +CIPRECVDATA remains rejected without a qualified pull transaction. UDP, remote-info headers and callback storage are not supported in this increment. Existing unknown-prefix regression remains fail-closed.

## Storage

Implement existing public esp8266_read for compiled linear/ring stream buffers. Check session/link generation, table, state, storage geometry and loss latch. Clean closed streams may drain; no port I/O. Linear appends until end and resets offsets when fully drained; ring uses free consumed space immediately. No partial acceptance of an offered chunk on overflow; latch data loss and invalidate link and session conservatively for all overflow policies. Previously delivered bytes cannot be revoked. Caller must keep buffer and destination disjoint. No hidden compaction. O(n) byte copies plus bounded connection lookup. No event notifications yet.

## Tests and limitations

test_stream_rx.c: 32 combinations per enabled storage mode (8 RX budgets x 2 mux modes x 2 clock origins); binary data containing NUL, CR/LF, OK, prompt, non-ASCII; stale identity, ring wrap, zero length, unknown grammar, overflow, stalled frame deadline, changed generation, passive replacement. Synthetic network qualification, not evidence that production firmware capabilities/modes have been established. New network fields change handle ABI. No new public signature or macro. Registered in CMake and optimized run_tests.sh. CI pending. Next: network mode/capability qualification, connection lifecycle APIs, passive pull, UDP and callback delivery. No HIL/WCET claim.

References: Espressif ESP8266 ESP-AT v2.2 TCP/IP AT commands https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html ; ESP8266 ESP-AT v2.3 TCP/IP examples https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Examples/TCP-IP_AT_Examples.html ; existing parser P01-P08 contracts.
