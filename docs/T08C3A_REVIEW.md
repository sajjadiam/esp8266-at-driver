# ESP-03 T08C3A — GMR identity extraction

Status: bounded complete-line accumulator implemented; CI pending at creation. Baseline T08C2 6b05c7b07d3006503be101d75037a42a88b22c9e: both host compiler jobs passed in run 47682099479; full matrix still running at last observation.

## Evidence and scope

Espressif ESP-AT v2.3.0.0 ESP8266 Basic AT Commands documents AT library version, platform SDK version, compilation information and configurable binary version followed by OK. Its illustrative example is explicitly ESP32, not an ESP8266 qualification transcript. A community ESP8266 transcript also illustrates SDK v3.4 with a git suffix and distinct AT/library and binary versions. Neither source authenticates the connected firmware or its build. NONOS and custom firmware require independently qualified grammar evidence; do not infer family from a numeric version or the module label alone.

## Internal interface

esp8266_gmr_begin binds caller-owned identity storage. esp8266_gmr_line consumes a complete, length-delimited LINE token (no CR/LF). The transport/executor owns framing, TX acceptance, response ownership, timing and fault observation. The accumulator is not wired into the live handle or public process in this substage.

- AT, SDK, compile and optional Bin lines are recognized by exact case-sensitive prefixes. Each field is accepted at most once in any order. AT/SDK/compile are mandatory for terminal OK; absent Bin is allowed for unqualified diagnostics only.
- Numeric components are uint16_t (0..65535), 3..4 for AT/Bin and 2..4 for SDK, with optional leading v for SDK. A component has at most five digits. Missing trailing numeric components remain zero; raw spelling/arity/suffix are preserved in identity bytes. Overflow, extra components, malformed numeric prefixes and unrecognized lines fail closed.
- The accepted metadata lines are copied unchanged in arrival order, with canonical CR/LF separators. Optional leading AT+GMR echo, empty lines and terminal OK are excluded. Build suffix, SDK git suffix, compile time and binary/module label are retained without interpreting them as authenticated hashes, timestamps or hardware proof. Exact identity comparison is order-sensitive; no hash-only comparison, normalization or truncation.
- Candidate family is ESP_AT only if all four fields and an exact " - ESP8266 - " marker in the AT metadata suffix are present. This is a conservative textual classification, not a proof of hardware, grammar, origin or capabilities. Otherwise UNKNOWN. No capability bits or profile selected. Numeric version equality is never sufficient for qualification.
- Fatal wire rejection transitions to FAILED without writing the rejected line or altering previously accepted metadata. Incomplete/failed candidates are not published. Terminal OK requires complete mandatory fields. Caller storage is not cleared on begin. Disjoint ownership is required; bounds are checked before copying. No heap, callbacks, session change or public API addition.

## Complexity and storage

O(L) processing per complete line, O(1) auxiliary numeric/field state, caller-owned O(total metadata bytes) exact identity storage. The existing line parser must bound LINE length, and the executor must account for the accumulator's per-line scan/copy work. No new fields in esp8266_handle_t, config or port in this substage. No fixed extra transcript allocation inside core. Integration must supply sufficiently sized disjoint workspace and preserve identity until exact profile matching; command scratch capacity of 8 bytes alone is not sufficient. There is no measured stack/WCET or target link/HIL result.

## Tests

test_gmr.c registered in CMake and run_tests.sh. 48 field-order/echo cases (4! x 2), 7 accepted and 24 rejected lexical fixtures, non-ASCII rejection, every first-line capacity from 1 through required+1, 4 duplicate field cases, duplicate/late echo, 10 family evidence cases and 7 missing mandatory field masks. Fixture text is synthetic and not a captured firmware trace. Tests check exact identity bytes, capacity boundary, no rejected-line write, independent version values, UINT16_MAX and lifecycle guards. These are authored scenarios, not confirmed passing results until CI finishes.

## Next

T08C3B: connect bounded GMR TX/RX transport and candidate extraction, including exact identity workspace ownership, retained AT tail handling, absolute deadlines, echo/URC policy and no public mailbox. T08C4: match exact build identity and qualified grammar, never infer capabilities from GMR alone. Session commit, software reset and public process integration remain incomplete.

## References

- https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Basic_AT_Commands.html
- https://embeddedgo.github.io/2024/01/01/go_http_server_on_teensy4.html
- Repository docs/AT_COMPATIBILITY.md and T08C2_REVIEW.md.
