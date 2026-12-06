# ESP-02 P08 — bounded parser dispatch review

Baseline: approved P07, main commit a1f478329962316d8d11e51ef305a61aa359ca08. P08 is local, pending owner approval.

## Implementation

`esp8266_parser_dispatch` guards loss and absolute deadlines, validates retained chunk geometry, and dispatches at most one text/header octet or one binary prefix bounded by the supplied byte budget. It arms the existing frame deadline on header recognition. Explicit IPD mode selects active or passive grammar; the receive-data grammar carries its independent response authorization. Unknown IPD mode fails closed. Each invocation returns at most one token. The owner must dispatch it before proceeding.

`PAYLOAD` is a borrowed, unconsumed prefix. The synchronous owner routes only that prefix, then calls `esp8266_parser_dispatch_commit` with the accepted count. Zero acceptance changes no state; a fresh offer can be obtained on retry. Positive commits invalidate the offer. Offers are not authenticated or replay-protected: callers must not reuse stale offers or mutate the parser/workspace between offering and committing. Discard advances only the bounded known-length prefix. The caller retains responsibility for transport loss and completion metadata. Zero-length frames emit FRAME_START with no later FRAME_END.

A supplied clock sample is used per dispatch; the caller must refresh it according to scheduling requirements. Guard runs before consuming bytes even with zero budget. Argument validation precedes guard; invalid storage is an owner-contract violation. Loss/deadline failures leave retained RX offsets for diagnosis; caller must discard untrusted RX, latch root fault, invalidate session and handle outstanding transactions. No UART callbacks, event publication, network storage, transaction execution, automatic recovery, heap or persistent context layout change. Input descriptor, results and temporary stack size are ABI-dependent. No new public API or macro.

## Verification

`./run_p08_review.sh` completed with GCC and Clang: six P08 sanitizer executions, 42 P01–P07 regression executions, 48 default CTest runs, ten independent header checks and six freestanding syntax checks. P08 exercises 48 chunk/discard combinations per run (288 total), synchronous partial acceptance, zero acceptance, oversized commit rejection, binary control bytes, trailing text, passive notification and pull, prompt authorization, unknown grammar, deadline wraparound, zero budget, stream loss, sticky LOST and invalid chunk geometry.

Full optional matrix not rerun locally; target link, stack/WCET measurements and HIL not performed. P08 is framing integration, not the transaction/URC dispatcher or process engine. Next P09: partition-invariance tests and fuzzing.
