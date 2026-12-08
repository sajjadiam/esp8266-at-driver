# ESP-06C2A — Offline HIL evidence checker

Baseline 9da0a52211382d3aa1609157a029926102dded1b. Host-side Python 3.10+ standard-library tool, not a hardware
controller. First four supported scenarios are HIL-01 controlled bootstrap and
HIL-07/08/09 reset/enable/power recovery. Remaining ten scenarios are NOT_RUN;
their validators and board harness are not implemented.

## Capture contract (schema 1)

Record the full firmware/board identity and exact tested Git commit. Retain
raw logic-analyzer or equivalent independent capture and the normalized JSON
trace. Use an externally calibrated common microsecond clock (nonwrapping).
Do not synthesize missing events from driver state, assume idle from DMA TC,
or normalize away unexpected UART traffic. Capture must cover the entire
case, including the previous epoch through READY. Any extra, missing,
ambiguous or conflicting physical event must be treated as failed evidence
by the operator; this checker cannot inspect arbitrary analyzer formats.

Trace top-level keys: schema=1, case, source ("model"/"hardware"), commit
(full 40 lowercase hex SHA), board (identifier including revision),
firmware_sha256, capture_sha256, actuator ("reset"/"enable"/"power"),
hold_us, settle_us, deadline_us (explicit board-approved limits), events.
SHA-256 strings are lowercase hex. All times are integer microseconds.
Each event has kind, t_us, session. Ordered events:

| kind | evidence to record |
|---|---|
| begin | admission, old session (0 for bootstrap, >0 for recovery) |
| tx_idle | independently proven UART/DMA/FIFO/shifter retirement |
| inactive | actual actuator electrical inactive state |
| rx_retired | old producer and RX epoch retired; fresh RX armed |
| released | actual release into normal flash boot |
| boot_qualified | board-qualified fresh normal AT command boundary |
| at_tx | exact wire_hex 41540d0a (actual AT CRLF) |
| at_ok | exact wire_hex 4f4b0d0a (terminal OK line) |
| gmr_tx | exact wire_hex 41542b474d520d0a |
| gmr_ok | successful GMR with identity_sha256 (digest of qualified identity bytes) |
| ready | synchronized publication with session incremented exactly once |

Normalized TX records represent complete wire commands, not queue acceptance.
All prior events retain the old session. Record at_ok as the terminal line
without leading blank lines. Record gmr_ok only after exact identity matching
and terminal OK; checker validates digest shape, not identity semantics.
The board harness must additionally verify no unexplained bytes, physical
timing, fresh epoch provenance and instrument accuracy. The checker validates
order, session, wire token values, configured duration limits, trace syntax
and capture SHA-256. It cannot authenticate hardware provenance or verify
that operator-normalized events are faithful to raw capture. Model evidence
can pass the structural check but always leaves HIL status NOT_RUN. Hardware
PASS means declared hardware evidence passed these limited checks, not release
qualification. A malformed capture is evidence FAIL, not a measured DUT FAIL.

Run:
```sh
python3 tools/hil/hil_check.py --commit "$(git rev-parse HEAD)" \
  --trace trace.json --capture capture.bin --require-hardware
python3 tools/hil/test_hil_check.py
```

Exit 0 = valid evidence, 1 = invalid evidence/input, 2 = model evidence
when hardware required (argparse also uses 2 for CLI errors). JSON report
contains all 14 cases; only the evaluated case can be marked PASS. Actual
hardware FAIL/SKIP recording, multi-case aggregation, automated stimulus,
instrument decoder, target firmware and physical HIL execution remain open.
Do not commit raw traces containing credentials or identifying information.
CI runs only the synthetic unit tests, never a hardware job.
