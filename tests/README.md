# Verification plan

Status: planned only; no test execution or CI yet.

ESP-01: deterministic mock UART/clock and optional controls; strict independent header compilation; invalid configs, capability combinations, multi-instance and bounded process. ESP-02: partition all representative frames at each byte boundary, byte-at-a-time and randomized chunking, all byte values, control keywords in binary, malformed decimal lengths, overflow, oversized line, RX gaps, truncated payload, concatenation and URC interleaving. Property: partition-invariant token stream for identical bytes/config; binary body never emits AT tokens. Add libFuzzer/ASan/UBSan harness with bounded input and reproducible regression corpus.

ESP-03: partial TX/BUSY/error, late responses across timeout/cancel, early response before TX done, prompt absence, SEND FAIL, unexpected ready, wrap-around, mailbox pressure, zero RX budget, continuous stream starvation, reset with queued TX, no hardware recovery, EN/RST/power separately, stuck quiescence, retry exhaustion. Property: at most one terminal per admitted ID, no new command in unsynchronized state, no replay. ESP-04 onward: versioned transcripts, unsupported features, Wi-Fi and network, link ID reuse, UDP boundary evidence, passive close, security/persistence, feature matrices.

CI plan: GCC/Clang strict C11 (-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror), independent public headers, ASan/UBSan with nonrecovering errors, minimal/full configurations, ARM Cortex-M compile; ARMCLANG when available. No empty workflow pretending to verify nonexistent code.

HIL: reference MCU/module to be selected by owner; actual IT/DMA/polling only claimed when tested. Python host harness checks binary integrity, traffic fragmentation, connection lifecycle, reset and UART faults, stress, resource measurements and service latency. Mock cannot validate electrical behavior, true ISR/DMA races or firmware behavior. Record compiler, flags, firmware, board, exact commit and results.
