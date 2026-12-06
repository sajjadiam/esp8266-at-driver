# ESP8266 AT Driver

Portable, asynchronous, non-blocking ESP8266 AT driver in ISO C11 for MCU-independent embedded systems.

**Status: ESP-02 — approved APIs 01–16, P01–P09 host-validated parser and T01–T07 primitives.** Owner-approved APIs 01–12: init, deinit, start, recover, build_command, submit, cancel, take_result, take_event, get_snapshot, get_fault, get_firmware_info. Start/recover/submit are admission only; only unexposed cancellation finishes synchronously. No executable process/parser/probe/recovery engine yet. No real firmware or HIL qualification. Local API12 review: 158 host checks (including feature-disabled checks), 24 default CTest runs, six freestanding syntax checks. No target linking or WCET measurement. API 16 (`esp8266_next_deadline`) owner-approved: optional read-only retained statistics getter. Local review: 158 prior checks, 6 active getter tests, 10 feature-excluded checks, 26 default CTest runs, six freestanding syntax checks. No parser, process engine or HIL claim. API 14 (`esp8266_reset_statistics`) owner-approved: reset only optional caller-owned statistics, allowed during active operations. Local review: 224 host checks including excluded-feature checks, 28 default CTest runs, six freestanding syntax checks. No parser/process or HIL claim. API 15 (`esp8266_has_pending`) owner-approved: conservative immediate service hint. Local review: six targeted sanitizer runs, 30 default CTest runs, three default freestanding syntax checks. Full optional matrix not rerun locally. No executable process engine or sleep-race qualification. API 16 (`esp8266_next_deadline`) owner-approved: select the earliest armed deadline relative to one clock sample using unsigned half-range ordering. Local review: 12 targeted sanitizer executions covering 37,632 injected deadline combinations; 32 default CTest runs and six freestanding syntax checks passed. Full optional regression matrix not rerun locally. No executable process engine, HIL, target link, WCET or stack qualification. ESP-02 P01 owner-approved: internal one-octet text framer, strict CR/LF, early binary-prefix handoff and sticky LOST. Partial CR now prevents submit/software reset. Six targeted parser sanitizer runs, ten active recovery/submit regression runs, 34 default CTest runs, ten header checks and six freestanding syntax checks passed locally. Full optional matrix not rerun locally. No UART executor, header/payload processing or HIL. ESP-02 P02 owner-approved: context-qualified single-octet prompt recognition. P01/P02 each passed six targeted sanitizer runs; 36 default CTest runs, eight header checks and six freestanding syntax checks passed locally. No full optional matrix rerun locally, no dispatcher or HIL. ESP-02 P03 owner-approved: bounded unsigned decimal accumulator with rejection preserving the value. Six targeted sanitizer runs, 64,512 numeric cases, 12 P01/P02 regression runs, 38 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No full optional matrix rerun locally, target link or HIL. ESP-02 P04 owner-approved: active IPD header framing with explicit qualified grammar and borrowed lexical IP span; quoted-address form requires profile qualification. Six targeted sanitizer runs, 18 parser regression runs, 40 default CTest runs and six freestanding syntax checks passed locally. No binary execution, endpoint semantic validation, full optional matrix rerun locally, target link or HIL. ESP-02 P05 owner-approved: exact binary prefix accounting and irreversible frame discard. Six targeted sanitizer runs, 24 parser regression runs, 42 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No payload routing, full optional matrix rerun locally, target link or HIL. ESP-02 P06 owner-approved: passive IPD notification and qualified receive-data response framing; six targeted sanitizer runs, 30 parser regression runs, 44 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No payload routing, full optional matrix rerun locally, target link or HIL. ESP-02 P07 owner-approved: sticky framing loss and absolute frame deadline guard, including zero-length active IPD deadline fix. Six targeted sanitizer runs, 36 parser regression runs, 46 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No UART executor, full optional matrix rerun locally, target link or HIL. ESP-02 P08 owner-approved: bounded parser dispatch with synchronous payload offer/commit. Six targeted sanitizer runs, 42 parser regression runs, 48 default CTest runs, ten independent header checks and six freestanding syntax checks passed locally. No UART executor, full optional matrix rerun locally, target link or HIL. ESP-02 P09 owner-approved: partition-invariance regression and opt-in libFuzzer harness. Six targeted sanitizer runs, 43,392 partition comparisons, 48 prior parser regression runs, 50 default CTest runs, ten header checks and six freestanding syntax checks passed locally. A 100,000-run fuzz campaign completed without reported failures. Production unchanged. Synthetic corpus; no independent grammar oracle, full optional matrix rerun locally, target link, real UART or HIL. ESP-03 T01 owner-approved: bounded RX, TX copy-accept and quiescence primitives. Six targeted sanitizer runs, 54 parser regression runs, 52 CTest runs, twelve header checks and six freestanding syntax checks passed locally (final checks completed separately after tool time limit). No public process executor, target link, full optional matrix rerun locally or HIL. ESP-03 T02 owner-approved: exact length-delimited response classification for qualified ESP-AT 2.2/2.3 grammar. Six targeted sanitizer runs, 54 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No transaction execution, full optional matrix rerun locally, target link or HIL. Next increment T03: command transaction execution.

## Design goals

- Application-owned UART and timebase; optional hardware controls.
- Cooperative execution, static caller-owned storage, multiple instances.
- Binary-safe incremental parser and serialized AT transactions.
- Independent hardware, firmware and software capability models.
- Bare-metal and RTOS integration without mandatory vendor dependencies.

## Engineering baseline

- [Requirements and acceptance criteria](docs/requirements.md)
- [Architecture and design review](docs/architecture.md)
- [Proposed API and port contract (architecture baseline)](docs/API.md)
- [API 01/02 review and current implementation constraints](docs/API_01_02_REVIEW.md)
- [Firmware compatibility and references](docs/AT_COMPATIBILITY.md)
- [Porting guide](docs/PORTING_GUIDE.md)
- [Release checklist](docs/RELEASE_CHECKLIST.md)
- [Verification strategy](tests/README.md)
- [Changelog](CHANGELOG.md)

Normal AT mode is the initial target. Wi-Fi and network transport will be introduced incrementally. Development is on main; subsequent stages extend the approved architecture. No release tag without owner approval.

License: [MIT](LICENSE).

## Build and host test

```sh
cmake -S . -B build -DESP8266_SANITIZERS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Configure optional features in `src/esp8266_config.h` or via compiler definitions shared by all translation units (including the library). Use `-DBUILD_TESTING=OFF` for a library-only build. On a Linux host with GCC and Clang, run `./run_tests.sh` for the six-configuration plus supplemental sanitizer matrix and freestanding syntax checks. See [verification](tests/README.md) for evidence and limits. The driver cannot yet communicate with a module. The next increment is API 13 (`esp8266_get_statistics`); development remains on `main` only.

[Text framer review](docs/P01_REVIEW.md)

[Prompt recognition review](docs/P02_REVIEW.md)

[Decimal parser review](docs/P03_REVIEW.md)

[Active IPD header review](docs/P04_REVIEW.md)

[Binary payload review](docs/P05_REVIEW.md)

[Passive receive review](docs/P06_REVIEW.md)

[Framing guard review](docs/P07_REVIEW.md)

[Bounded parser dispatch review](docs/P08_REVIEW.md)

[Partition and fuzz review](docs/P09_REVIEW.md)

[Bounded UART review](docs/T01_REVIEW.md)

[Response classification review](docs/T02_REVIEW.md)

ESP-03 T03 owner-approved: bounded OK_ERROR command execution and completion candidates, six targeted sanitizer runs, 56 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No public process executor, terminal publication, full optional matrix rerun locally, target link or HIL. Next increment T04: prompt and payload transmission.
[Command execution review](docs/T03_REVIEW.md)

ESP-03 T04 owner-approved: qualified normal-mode TCP/TLS send, prompt and bounded borrowed/copy/stream payload execution. Ten active targeted sanitizer runs, six T03 regressions, 58 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No terminal publication, public process executor, target link, full optional matrix rerun locally or HIL. Next increment T05: terminal result publication.
[Send execution review](docs/T04_REVIEW.md)

ESP-03 T05 owner-approved: common terminal publisher, immediate cancellation integration and conservative invalidation. Six targeted sanitizer runs, six cancellation and six take-result regressions, 60 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T06: URC dispatch.
[Terminal publication review](docs/T05_REVIEW.md)

ESP-03 T06 owner-approved: qualified READY-session URC state dispatch, shared optional event enqueue, conservative connection invalidation. Twelve active targeted sanitizer runs, 62 CTest runs, sixteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T07: cancellation and late-response safety.
[URC dispatch review](docs/T06_REVIEW.md)

ESP-03 T07 owner-approved: cancellation/deadline resolution and unclaimed-line invalidation. Six targeted sanitizer runs, eighteen regression runs, 64 CTest runs, sixteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T08: fault and recovery execution.
[Cancellation review](docs/T07_REVIEW.md)

ESP-03 T08A owner-approved: root fault containment and bounded TX retirement, six targeted sanitizer runs, eighteen regression runs, 66 CTest runs, eighteen header checks and six freestanding syntax checks passed locally. No physical reset executor, RX retirement, bootstrap, public process, target link or HIL. Next increment T08B: physical recovery and RX boundary qualification.
[Fault containment review](docs/T08A_REVIEW.md)
