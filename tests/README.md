# Verification plan

Status: owner-approved APIs 01–16. Owner-approved APIs 01–12: init, deinit, start, recover, build_command, submit, cancel, take_result, take_event, get_snapshot, get_fault, get_firmware_info. Start/recover/submit are admission only; only unexposed cancellation finishes synchronously. No executable process/parser/probe/recovery engine yet. No real firmware or HIL qualification. Local API12 review: 158 host checks (including feature-disabled checks), 24 default CTest runs, six freestanding syntax checks. No target linking or WCET measurement. API 13 (`esp8266_get_statistics`) owner-approved: optional read-only retained statistics getter. Local review: 158 prior checks, 6 active getter tests, 10 feature-excluded checks, 26 default CTest runs, six freestanding syntax checks. No parser, process engine or HIL claim.

## Historical API 01/02 increment (2026-12-06)

Run `./run_tests.sh` on Linux with GCC and Clang. The approved package was rerun: 20 host test executions with ASan/UBSan (init and deinit, five configurations, two compilers) and six Clang freestanding syntax checks (Cortex-M0+, RV32IMAC and AVR, minimal/full) passed. Deinit exercises 3,840 injected state combinations per build plus three groups. Init reports zero backend calls. The default CMake/CTest build also passed both tests with GCC and Clang. This does not establish protocol correctness, target linking, physical TX quiescence or HIL. See [review notes](../docs/API_01_02_REVIEW.md).

The following plan and dated historical record describe the earlier infrastructure baseline; its old test commands and size measurements do not apply to the current headers.

ESP-01: deterministic mock UART/clock and optional controls; strict independent header compilation; invalid configs, capability combinations, multi-instance and bounded process. ESP-02: partition all representative frames at each byte boundary, byte-at-a-time and randomized chunking, all byte values, control keywords in binary, malformed decimal lengths, overflow, oversized line, RX gaps, truncated payload, concatenation and URC interleaving. Property: partition-invariant token stream for identical bytes/config; binary body never emits AT tokens. Add libFuzzer/ASan/UBSan harness with bounded input and reproducible regression corpus.

ESP-03: partial TX/BUSY/error, late responses across timeout/cancel, early response before TX done, prompt absence, SEND FAIL, unexpected ready, wrap-around, mailbox pressure, zero RX budget, continuous stream starvation, reset with queued TX, no hardware recovery, EN/RST/power separately, stuck quiescence, retry exhaustion. Property: at most one terminal per admitted ID, no new command in unsynchronized state, no replay. ESP-04 onward: versioned transcripts, unsupported features, Wi-Fi and network, link ID reuse, UDP boundary evidence, passive close, security/persistence, feature matrices.

CI plan: GCC/Clang strict C11 (-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror), independent public headers, ASan/UBSan with nonrecovering errors, minimal/full configurations, ARM Cortex-M compile; ARMCLANG when available. No empty workflow pretending to verify nonexistent code.

HIL: reference MCU/module to be selected by owner; actual IT/DMA/polling only claimed when tested. Python host harness checks binary integrity, traffic fragmentation, connection lifecycle, reset and UART faults, stress, resource measurements and service latency. Mock cannot validate electrical behavior, true ISR/DMA races or firmware behavior. Record compiler, flags, firmware, board, exact commit and results.

## ESP-01 recorded local execution (2026-12-05)

GCC 14.2.0 and Clang 17.0.0, CMake 3.31.6, Linux x86-64: four CTest builds (diagnostics OFF/ON per compiler), strict C11 warnings as errors, ASan and UBSan with nonrecovering errors: 4/4 passed. Independent headers compiled with both compilers (default configuration). Clang 17 freestanding `--target=arm-none-eabi -mcpu=cortex-m0plus -mthumb`: core object compiled with diagnostics OFF and ON, not linked or run. ARMCLANG 6 unavailable. All eight source/build/test Git blob hashes checked against the locally tested files before commit. No remote CI success claimed here.

The suite covers 512 coherent capability masks per build, all 11 mandatory-for-declared-capability callback omissions, unknown bits, UART-only null optional table, invalid UART/config/workspace values, repeated initialization, no backend calls during init/deinit, independent instances, one status-only poll with zero byte budgets, invalid budget, sticky overrun and invalid backend byte count, and modular time boundaries. Mock has no real RX queue, TX implementation, concurrency or electrical behavior. Diagnostics count exercised when enabled; no assertion of a complete diagnostic system.

Measured host `sizeof(esp8266_t)` is 96 bytes OFF and 104 bytes ON (both compilers, x86-64). Includes pointers/config, excludes caller buffers and port descriptor. Not MCU RAM or final driver footprint. ARM compile-only object `size` text totals were 1292/1332 bytes (default optimization, OFF/ON), not linked Flash. Do not infer throughput, stack or production resource requirements.

Reproduce:

```sh
for cc in gcc clang; do
  for diag in OFF ON; do
    b=build-$cc-$diag
    cmake -S . -B "$b" -DCMAKE_C_COMPILER="$cc" -DESP8266_DIAGNOSTICS="$diag" -DESP8266_SANITIZERS=ON
    cmake --build "$b" && ctest --test-dir "$b" --output-on-failure || exit 1
  done
done
```

API 14 (`esp8266_reset_statistics`) owner-approved: reset only optional caller-owned statistics, allowed during active operations. Local review: 224 host checks including excluded-feature checks, 28 default CTest runs, six freestanding syntax checks. No parser/process or HIL claim.

API 15 (`esp8266_has_pending`) owner-approved: conservative immediate service hint. Local review: six targeted sanitizer runs, 30 default CTest runs, three default freestanding syntax checks. Full optional matrix not rerun locally. No executable process engine or sleep-race qualification.

API 16 (`esp8266_next_deadline`) owner-approved: select the earliest armed deadline relative to one clock sample using unsigned half-range ordering. Local review: 12 targeted sanitizer executions covering 37,632 injected deadline combinations; 32 default CTest runs and six freestanding syntax checks passed. Full optional regression matrix not rerun locally. No executable process engine, HIL, target link, WCET or stack qualification.

ESP-02 P01 owner-approved: internal one-octet text framer, strict CR/LF, early binary-prefix handoff and sticky LOST. Partial CR now prevents submit/software reset. Six targeted parser sanitizer runs, ten active recovery/submit regression runs, 34 default CTest runs, ten header checks and six freestanding syntax checks passed locally. Full optional matrix not rerun locally. No UART executor, header/payload processing or HIL. Next increment P02: prompt recognition.

ESP-02 P02 owner-approved: context-qualified single-octet prompt recognition. P01/P02 each passed six targeted sanitizer runs; 36 default CTest runs, eight header checks and six freestanding syntax checks passed locally. No full optional matrix rerun locally, no dispatcher or HIL. Next increment P03: bounded decimal parsing.

ESP-02 P03 owner-approved: bounded unsigned decimal accumulator with rejection preserving the value. Six targeted sanitizer runs, 64,512 numeric cases, 12 P01/P02 regression runs, 38 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No full optional matrix rerun locally, target link or HIL. Next increment P04: active IPD header.

ESP-02 P04 owner-approved: active IPD header framing with explicit qualified grammar and borrowed lexical IP span; quoted-address form requires profile qualification. Six targeted sanitizer runs, 18 parser regression runs, 40 default CTest runs and six freestanding syntax checks passed locally. No binary execution, endpoint semantic validation, full optional matrix rerun locally, target link or HIL. Next increment P05: binary payload.

ESP-02 P05 owner-approved: exact binary prefix accounting and irreversible frame discard. Six targeted sanitizer runs, 24 parser regression runs, 42 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No payload routing, full optional matrix rerun locally, target link or HIL. Next increment P06: passive receive grammar.

ESP-02 P06 owner-approved: passive IPD notification and qualified receive-data response framing; six targeted sanitizer runs, 30 parser regression runs, 44 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No payload routing, full optional matrix rerun locally, target link or HIL. Next increment P07: loss and framing deadlines.

ESP-02 P07 owner-approved: sticky framing loss and absolute frame deadline guard, including zero-length active IPD deadline fix. Six targeted sanitizer runs, 36 parser regression runs, 46 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No UART executor, full optional matrix rerun locally, target link or HIL. Next increment P08: bounded parser dispatch.

ESP-02 P08 owner-approved: bounded parser dispatch with synchronous payload offer/commit. Six targeted sanitizer runs, 42 parser regression runs, 48 default CTest runs, ten independent header checks and six freestanding syntax checks passed locally. No UART executor, full optional matrix rerun locally, target link or HIL. Next increment P09: partition-invariance and fuzz tests.

ESP-02 P09 owner-approved: partition-invariance regression and opt-in libFuzzer harness. Six targeted sanitizer runs, 43,392 partition comparisons, 48 prior parser regression runs, 50 default CTest runs, ten header checks and six freestanding syntax checks passed locally. A 100,000-run fuzz campaign completed without reported failures. Production unchanged. Synthetic corpus; no independent grammar oracle, full optional matrix rerun locally, target link, real UART or HIL. Next increment ESP-03 T01: bounded UART port integration.

ESP-03 T01 owner-approved: bounded RX, TX copy-accept and quiescence primitives. Six targeted sanitizer runs, 54 parser regression runs, 52 CTest runs, twelve header checks and six freestanding syntax checks passed locally (final checks completed separately after tool time limit). No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T02: response classification.

ESP-03 T02 owner-approved: exact length-delimited response classification for qualified ESP-AT 2.2/2.3 grammar. Six targeted sanitizer runs, 54 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No transaction execution, full optional matrix rerun locally, target link or HIL. Next increment T03: command transaction execution.

ESP-03 T03 owner-approved: bounded OK_ERROR command execution and completion candidates, six targeted sanitizer runs, 56 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No public process executor, terminal publication, full optional matrix rerun locally, target link or HIL. Next increment T04: prompt and payload transmission.

ESP-03 T04 owner-approved: qualified normal-mode TCP/TLS send, prompt and bounded borrowed/copy/stream payload execution. Ten active targeted sanitizer runs, six T03 regressions, 58 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No terminal publication, public process executor, target link, full optional matrix rerun locally or HIL. Next increment T05: terminal result publication.

ESP-03 T05 owner-approved: common terminal publisher, immediate cancellation integration and conservative invalidation. Six targeted sanitizer runs, six cancellation and six take-result regressions, 60 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T06: URC dispatch.

ESP-03 T06 owner-approved: qualified READY-session URC state dispatch, shared optional event enqueue, conservative connection invalidation. Twelve active targeted sanitizer runs, 62 CTest runs, sixteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T07: cancellation and late-response safety.

ESP-03 T07 owner-approved: cancellation/deadline resolution and unclaimed-line invalidation. Six targeted sanitizer runs, eighteen regression runs, 64 CTest runs, sixteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T08: fault and recovery execution.

ESP-03 T08A owner-approved: root fault containment and bounded TX retirement, six targeted sanitizer runs, eighteen regression runs, 66 CTest runs, eighteen header checks and six freestanding syntax checks passed locally. No physical reset executor, RX retirement, bootstrap, public process, target link or HIL. Next increment T08B: physical recovery and RX boundary qualification.
