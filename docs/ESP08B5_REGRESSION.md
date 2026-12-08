# ESP-08B5 — Final host regression gate

## Exact source and evidence

Source revision: c984870240a393e6cce34bb5652b7cec511bb042.
Branch: main at verification. CI #100:
https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48025905634

| Job | Job ID | Conclusion |
|---|---|---|
| host (gcc) | 147338361977 | success |
| host (clang) | 147338361918 | success |
| matrix | 147338361455 | success |

Matrix logs report GCC 15.2.0, Clang 21.1.8 and GNU binutils 2.46,
native x86-64 Linux. The full script completed strict C11 warnings,
ASan/UBSan, API/link and feature audits, dependency audit, 100000
libFuzzer runs, and the optional configuration suites. The parser
partition test reported 7232 comparisons in each of 14 primary
compiler/configuration combinations. Server deadline property tests
reported 100000 iterations in each of 22 primary/independent
compiler/configuration combinations (2.2 million executions, not
necessarily distinct inputs). Eight independent server builds exercised
the public bootstrap fixture; the three linear-specific tests are
excluded in ring-only builds, not counted as active coverage there.
Both compilers passed server API symbol exclusion and typed-only checks.
Freestanding Cortex-M0+, RV32IMAC and ATmega328P minimal/full syntax
checks passed; these are not target links or target execution.

## Native resource evidence

Matched default configurations differ only by TCP_SERVER macro.
GCC -Os freestanding resource report, same CI #100 matrix log.

| Metric | Measurement |
|---|---:|
| handle delta | +280 B |
| core object text delta | +8152 B |
| core object data delta | 0 B |
| core object bss delta | 0 B |
| largest individual core frame off/on | 528 / 560 B |
| server state | 248 B |
| server plan (nested in state) | 200 B |
| server result | 24 B |

Core object text delta grew by 9 B versus CI #98; no handle growth.
Native object size is not linked target flash, sizeof is not target RAM,
and the largest single frame is not aggregate stack use. Caller storage
is additional.

## Classification and remaining gates

ESP-08 server software host regression gate satisfied on the exact
revision above. No new firmware profile or runtime policy is activated.
No real hardware HIL, target link, stack/latency/throughput measurements,
exact firmware artifact/GMR evidence or independent comprehensive
security audit has been supplied. R13 remains PARTIAL. The next
engineering task is target/HIL evidence preparation and qualification;
do not infer production compatibility from simulation. No release tag,
version publication or narrower scope approval is implied.

This document records historical exact-checkout results; a later commit
must pass its own CI before being selected as a release candidate.
