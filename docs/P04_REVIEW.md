# ESP-02 P04 — Active +IPD header framing

Baseline: approved P03 on main, 61ae3802fc8e6655d2ce374f1678403a18807590 (GitHub Actions success verified). P04 is local pending owner approval.

## Contract

`esp8266_parser_ipd_step` consumes one octet after the text framer retains `+IPD`. The caller supplies immutable, qualified active normal-mode grammar (`multiple`, `remote_info`, inclusive wire frame and link-ID limits). Unknown mode is not a default. Four grammar forms are supported: `+IPD,len:`, `+IPD,id,len:`, `+IPD,len,"ip",port:`, `+IPD,id,len,"ip",port:`. This is a quoted-IP grammar candidate; verify the exact firmware transcript/profile before enabling it. Unquoted remote addresses, passive notifications and `+CIPRECVDATA` are not implemented here.

The caller-owned line workspace retains the header without the final colon. The new private context bool `header_quoted` disambiguates colons within quoted IPv6 text. It is reset on header entry, framing loss, and successful header completion. Header collection is linear; at the unquoted colon a single bounded decode validates exact delimiters, nonempty numeric fields, limits and digit counts via P03. Maximum retained header is 75 bytes (4 prefix + 1 comma + 5 link digits + 1 comma + 10 length digits + 1 comma + 2 quotes + 45 IP bytes + 1 comma + 5 port digits), limited additionally by workspace capacity. The colon requires no storage. The length/ID/port ranges are inclusive; zero length, zero port and leading zeros within digit limits are accepted at the framing level, not proof of semantic validity. Wire length exceeding the qualified maximum causes LOST rather than an unsafe discard. Synthetic UINT32_MAX and UINT16_MAX cases are not claims of module support.

`FRAME_START` publishes exact length, wire link ID (zero in single mode), and optional borrowed IP text/port. For nonzero length it sets BINARY and exact remaining byte count; zero length immediately returns to TEXT with FRAME_START. Caller dispatches before any next byte or workspace write, decodes/validates IP semantics and link generation, handles zero length, arms/clears deadlines, and later selects storage or exact discard. IP lexical validation allows only ASCII hexadecimal digits, dot and colon, nonempty and <=45 bytes; it does not prove a valid IPv4/IPv6 address. The view is not NUL terminated. No payload processing, transport routing, or UDP boundary qualification. Malformed quote placement may be rejected only at final unquoted colon, invalid byte, capacity bound, or future frame timeout; it cannot emit a text token. Invalid arguments and other-prefix BLOCKED do not consume; other malformed/overflow results consume and enter sticky LOST. No automatic resync, hardware I/O or allocation. Timers, root faults, statistics and chunk offsets are dispatcher responsibilities. P05/P07 must integrate these responsibilities. The parser remains compiled in minimal builds to guard against data being interpreted as text.

No change to esp8266.c, config/port headers or existing tests. The public handle's private-by-contract parser member layout changes by one bool, not a fixed sizeof increment. Recompile all translation units. No new public API or configuration switch.

## References and limits

- ESP8266 ESP-AT v2.3, CIPDINFO, CIPRECVMODE, CIPRECVDATA, and network addresses: https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
- ESP8266 ESP-AT v2.3, active data example: https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Examples/TCP-IP_AT_Examples.html
- ESP8266 ESP-AT v2.1 explicit +IPD layout: https://docs.espressif.com/projects/esp-at/en/release-v2.1.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
- ESP32 v3.2 explicitly documents the quoted remote IP forms: https://docs.espressif.com/projects/esp-at/en/release-v3.2.0.0/esp32/AT_Command_Set/index.html (cross-family evidence only, not ESP8266 hardware qualification).
- Coding baseline: https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md

The ESP8266 v2.3 documentation establishes the options and IPv4/IPv6 support, but does not explicitly enumerate all active IPD quote variants in its CIPDINFO section. The quoted grammar is therefore conditional on profile/transcript qualification, not an asserted universal ESP8266 grammar. No HIL or real transcript captures were performed.

## Verification

Reproduce `./run_p04_review.sh`. Final exact source: GCC 14.2 and Clang 17 strict C11 ASan/UBSan, default/minimal/full: 6 targeted P04 runs (416 two-chunk/capacity cases, 29 malformed/overflow cases, 77 capacity sweeps and 256 octet cases per run); 18 targeted P01–P03 regression runs; default CTest 40/40 across both compilers; 10 independent header checks; 6 Clang freestanding syntax checks (AVR, Cortex-M0+, RV32IMAC minimal/full). Initial test oracle accidentally selected remote-info grammar for the plain length-only octet sweep; fixed the fixture and reran the complete targeted matrix. No production code change was required for that failure. Full optional matrix not rerun locally, no target linking, WCET or stack measurement. See test-results.txt.

Next: P05 known-length binary payload processing and exact discard, including zero-length behavior and no interpretation of AT markers in binary.
