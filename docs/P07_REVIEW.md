# ESP-02 P07 — Stream loss and absolute frame deadline

Baseline: approved P06, main commit c5b1a1a7eee8a41b462902d880611a50cf0acf06; GitHub Actions completed/success observed. P07 remains local pending owner approval.

## Contract

`esp8266_parser_frame_arm` arms one absolute deadline on HEADER recognition (including passive notifications and receive-data responses). Valid interval is 1..INT32_MAX ms; zero is a valid resulting deadline. No renewal on progress, transition to BINARY or DISCARD_BINARY. Caller arms immediately on HEADER and supplies a sampled monotonic modulo-32-bit clock. The half-range service contract requires checking before the elapsed time since deadline reaches 2^31 ticks. This is a whole-frame completion deadline, not an idle/inter-byte timer. Ordinary partial text lines or a partial data prefix before HEADER recognition are not covered. Transaction deadlines and bounded service remain separate.

`esp8266_parser_guard` checks loss before expiration; already LOST returns SYNC_LOST without mutation. Any untrusted batch, UART gap or backend fault must be classified by the future port executor and supplied as stream_lost=true; no bytes from that batch may be fed. A newly observed gap produces DATA_LOSS; an armed, expired deadline produces TIMEOUT. Both enter sticky LOST and disarm the timer, retaining length and chunk counters for diagnosis. Guard returns OK for an unarmed healthy context, so caller must arm at HEADER handoff; it is not a substitute for scheduling or state validation. No callback, I/O, allocation, new layout, macros or public APIs.

Existing framing/overflow failures now disarm the frame timer through the common lose primitive. Active +IPD zero length clears the deadline on successful completion, matching passive paths (fix to P04). DISCARD_BINARY is only for a trusted length, and cannot repair a transport gap; timeout while discarding is fatal too. No automatic recovery or token scanning. Future dispatcher must discard untrusted RX, invalidate synchronization/session-related transport state, preserve root fault, and complete affected transactions. It must not publish a success or transmit further AT commands after a guard failure. Timing is supplied by caller, not measured inside the parser. Guard checks must precede RX/dispatch and further TX. P07 does not implement process, port result validation, lifecycle or transaction fault publishing.

## Verification

Reproduce `./run_p07_review.sh`. Actual GCC 14.2 and Clang 17 strict C11 ASan/UBSan default/minimal/full: six P07 runs, each 192 deadline combinations (4 origins x 4 intervals x 4 elapsed samples x 3 phases), 10 injected loss geometries, invalid arguments, no renewal, active zero-length completion, discard timeout and header framing/overflow timer retirement. 36 targeted P01–P06 regression runs passed. Default CTest: 46/46 across both compilers. Independent header syntax: 10/10; freestanding AVR/Cortex-M0+/RV32IMAC minimal/full syntax: six checks. Existing core, public/config/port headers and all prior test files unchanged. Full optional matrix not rerun locally, no target linking, WCET/stack measurement or HIL. See test-results.txt.

References: existing port contract in src/esp8266_port.h (RX fault snapshot and batch rejection), interval limit in src/esp8266_config.h, and approved scheduler APIs. Coding reference: https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md.

Next P08: bounded protocol dispatcher integration, explicit qualified grammar selection, synchronous token consumption and failure propagation; no claim of completed AT transaction engine yet.
