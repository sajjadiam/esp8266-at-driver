# Changelog

## Unreleased

### API migration (unreleased)

- `esp8266_buffered_port_tx_take` now accepts `(backend, staging, ticket)`.
  Supply `esp8266_buffered_tx_staging_t` with data and capacity. The descriptor
  is not retained; physical staging lifetime and ticket retirement are unchanged.
- `esp8266_build_command` now accepts `(handle, request, output)`.
  Set `esp8266_command_output_t.destination` and `.written`; neither
  pointer is retained and both outputs remain unchanged on failure.
- `esp8266_read` now accepts `(handle, read_request, received)` with
  `esp8266_read_request_t` holding connection and destination pointers.
  `esp8266_pull_rx` now accepts `(handle, pull_request, transaction_id)`
  with `esp8266_pull_request_t` holding connection and maximum. Neither
  request is retained; failure leaves the existing output unchanged.
- `esp8266_send` and `esp8266_send_datagram` now accept `(handle, request,
  transaction_id)`. Set `request.connection` for stream and
  `request.send.connection` for UDP. The identity pointer is read at admission;
  payload/provider lifetime remains governed by TX mode. Rebuild consumers.
- `esp8266_server_start` now accepts `(handle, request, transaction_id)`.
  Move listener configuration, firmware idle timeout and parent deadline into
  `esp8266_server_start_request_t`. No request pointer is retained. This is a
  source/ABI-breaking change; rebuild all consumers. See the TCP server guide.

### Current engineering scope (ESP-03 through ESP-08)

- Implemented cooperative transaction/process engine, qualified bootstrap,
  recovery, profile-gated TCP/TLS client and UDP, typed Wi-Fi and optional
  IRQ/DMA/physical recovery ports.
- Added host integration and rearming, fourteen offline HIL evidence
  validators, native resource inventory, API/link and feature-mask audits,
  and a bounded owner-service example.
- Hardened declared span isolation and physical recovery transition gates.
- Implemented optional exclusive TCP server lifecycle, parent IDs and
  independent results, inbound socket ownership, graceful stop, public
  cancellation and recovery retention. Qualified host simulation only.
- Refreshed command coverage and requirements traceability. The original
  R13 scope remains open; no complete HIL, product target resource
  qualification or production release is claimed.
- P0–P4-02 optimization freeze: optional client/passive RX/recovery
  isolation, shared single-client RX arena, compact immutable rules,
  Wi-Fi resource isolation, port link audit and bounded admission stack
  reductions. See [hardware handoff](docs/HARDWARE_HANDOFF.md). Partial
  external board evidence exists, but TCP data path remains unqualified.
- No release tag or version publication. Historical incremental notes below
  describe their original baseline rather than current implementation.

### Historical development increments

- ESP-00: proposed requirements, architecture, port/API contracts, initial documentation-based firmware matrix and verification plan.
- ESP-00 architecture approved by owner on 2026-12-05.
- ESP-01: C11 typed instance, mandatory/optional port, capability and config validation, wrap-safe time helpers, bounded status-only fault polling, optional diagnostics, mock tests and CMake/CI.
- Local infrastructure tests pass; no AT protocol, release or hardware support claim.

- ESP-01 review increment (2026-12-06): owner-approved public/config/port headers and API 01/02 implementation, including mandatory TX quiescence tracking. Other APIs remain unimplemented; old status-only process prototype and incompatible test harness superseded.
- Updated CMake and CI to test the approved init/deinit scope; no release or hardware qualification claim.

- ESP-01 approved increment (2026-12-06): Owner-approved APIs 01–12: init, deinit, start, recover, build_command, submit, cancel, take_result, take_event, get_snapshot, get_fault, get_firmware_info. Start/recover/submit are admission only; only unexposed cancellation finishes synchronously. No executable process/parser/probe/recovery engine yet. No real firmware or HIL qualification. Local API12 review: 158 host checks (including feature-disabled checks), 24 default CTest runs, six freestanding syntax checks. No target linking or WCET measurement. Next API 13: optional statistics getter.

- API 13 (`esp8266_get_statistics`) owner-approved: optional read-only retained statistics getter. Local review: 158 prior checks, 6 active getter tests, 10 feature-excluded checks, 26 default CTest runs, six freestanding syntax checks. No parser, process engine or HIL claim.

- API 14 (`esp8266_reset_statistics`) owner-approved: reset only optional caller-owned statistics, allowed during active operations. Local review: 224 host checks including excluded-feature checks, 28 default CTest runs, six freestanding syntax checks. No parser/process or HIL claim.

- API 15 (`esp8266_has_pending`) owner-approved: conservative immediate service hint. Local review: six targeted sanitizer runs, 30 default CTest runs, three default freestanding syntax checks. Full optional matrix not rerun locally. No executable process engine or sleep-race qualification.

- API 16 (`esp8266_next_deadline`) owner-approved: select the earliest armed deadline relative to one clock sample using unsigned half-range ordering. Local review: 12 targeted sanitizer executions covering 37,632 injected deadline combinations; 32 default CTest runs and six freestanding syntax checks passed. Full optional regression matrix not rerun locally. No executable process engine, HIL, target link, WCET or stack qualification.

- ESP-02 P01 owner-approved: internal one-octet text framer, strict CR/LF, early binary-prefix handoff and sticky LOST. Partial CR now prevents submit/software reset. Six targeted parser sanitizer runs, ten active recovery/submit regression runs, 34 default CTest runs, ten header checks and six freestanding syntax checks passed locally. Full optional matrix not rerun locally. No UART executor, header/payload processing or HIL. Next increment P02: prompt recognition.

- ESP-02 P02 owner-approved: context-qualified single-octet prompt recognition. P01/P02 each passed six targeted sanitizer runs; 36 default CTest runs, eight header checks and six freestanding syntax checks passed locally. No full optional matrix rerun locally, no dispatcher or HIL. Next increment P03: bounded decimal parsing.

- ESP-02 P03 owner-approved: bounded unsigned decimal accumulator with rejection preserving the value. Six targeted sanitizer runs, 64,512 numeric cases, 12 P01/P02 regression runs, 38 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No full optional matrix rerun locally, target link or HIL. Next increment P04: active IPD header.

- ESP-02 P04 owner-approved: active IPD header framing with explicit qualified grammar and borrowed lexical IP span; quoted-address form requires profile qualification. Six targeted sanitizer runs, 18 parser regression runs, 40 default CTest runs and six freestanding syntax checks passed locally. No binary execution, endpoint semantic validation, full optional matrix rerun locally, target link or HIL. Next increment P05: binary payload.

- ESP-02 P05 owner-approved: exact binary prefix accounting and irreversible frame discard. Six targeted sanitizer runs, 24 parser regression runs, 42 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No payload routing, full optional matrix rerun locally, target link or HIL. Next increment P06: passive receive grammar.

- ESP-02 P06 owner-approved: passive IPD notification and qualified receive-data response framing; six targeted sanitizer runs, 30 parser regression runs, 44 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No payload routing, full optional matrix rerun locally, target link or HIL. Next increment P07: loss and framing deadlines.

ESP-02 P07 owner-approved: sticky framing loss and absolute frame deadline guard, including zero-length active IPD deadline fix. Six targeted sanitizer runs, 36 parser regression runs, 46 default CTest runs, ten header checks and six freestanding syntax checks passed locally. No UART executor, full optional matrix rerun locally, target link or HIL. Next increment P08: bounded parser dispatch.

- ESP-02 P08 owner-approved: bounded parser dispatch with synchronous payload offer/commit. Six targeted sanitizer runs, 42 parser regression runs, 48 default CTest runs, ten independent header checks and six freestanding syntax checks passed locally. No UART executor, full optional matrix rerun locally, target link or HIL. Next increment P09: partition-invariance and fuzz tests.

- ESP-02 P09 owner-approved: partition-invariance regression and opt-in libFuzzer harness. Six targeted sanitizer runs, 43,392 partition comparisons, 48 prior parser regression runs, 50 default CTest runs, ten header checks and six freestanding syntax checks passed locally. A 100,000-run fuzz campaign completed without reported failures. Production unchanged. Synthetic corpus; no independent grammar oracle, full optional matrix rerun locally, target link, real UART or HIL. Next increment ESP-03 T01: bounded UART port integration.

- ESP-03 T01 owner-approved: bounded RX, TX copy-accept and quiescence primitives. Six targeted sanitizer runs, 54 parser regression runs, 52 CTest runs, twelve header checks and six freestanding syntax checks passed locally (final checks completed separately after tool time limit). No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T02: response classification.

- ESP-03 T02 owner-approved: exact length-delimited response classification for qualified ESP-AT 2.2/2.3 grammar. Six targeted sanitizer runs, 54 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No transaction execution, full optional matrix rerun locally, target link or HIL. Next increment T03: command transaction execution.

- ESP-03 T03 owner-approved: bounded OK_ERROR command execution and completion candidates, six targeted sanitizer runs, 56 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No public process executor, terminal publication, full optional matrix rerun locally, target link or HIL. Next increment T04: prompt and payload transmission.

- ESP-03 T04 owner-approved: qualified normal-mode TCP/TLS send, prompt and bounded borrowed/copy/stream payload execution. Ten active targeted sanitizer runs, six T03 regressions, 58 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No terminal publication, public process executor, target link, full optional matrix rerun locally or HIL. Next increment T05: terminal result publication.

- ESP-03 T05 owner-approved: common terminal publisher, immediate cancellation integration and conservative invalidation. Six targeted sanitizer runs, six cancellation and six take-result regressions, 60 CTest runs, fourteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T06: URC dispatch.

- ESP-03 T06 owner-approved: qualified READY-session URC state dispatch, shared optional event enqueue, conservative connection invalidation. Twelve active targeted sanitizer runs, 62 CTest runs, sixteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T07: cancellation and late-response safety.

- ESP-03 T07 owner-approved: cancellation/deadline resolution and unclaimed-line invalidation. Six targeted sanitizer runs, eighteen regression runs, 64 CTest runs, sixteen header checks and six freestanding syntax checks passed locally. No public process executor, target link, full optional matrix rerun locally or HIL. Next increment T08: fault and recovery execution.

- ESP-03 T08A owner-approved: root fault containment and bounded TX retirement, six targeted sanitizer runs, eighteen regression runs, 66 CTest runs, eighteen header checks and six freestanding syntax checks passed locally. No physical reset executor, RX retirement, bootstrap, public process, target link or HIL. Next increment T08B: physical recovery and RX boundary qualification.
