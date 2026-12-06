# ESP-02 P02 — Prompt recognition review

Baseline: approved P01 at main commit 029ba8f6006ad08ede03a1a22edcbbb60bf627a7. Remote CI success verified. P02 is local, awaiting owner approval.

## Implementation

`esp8266_parser_text_step` now takes a fourth parameter, `bool prompt_expected`, and can return the appended internal result `ESP8266_PARSE_PROMPT`. All previous result enum values are preserved. No public API, layout, configuration macro, or core implementation change. A clean TEXT boundary (zero line length, no pending CR) plus permission recognizes exactly one `>` octet. The result has zero length, with line storage and parser context unchanged. A leading unpermitted `>` is a consumed framing error, entering sticky LOST. A non-leading `>` remains ordinary text, subject to capacity. Pending CR has precedence, and HEADER/BINARY/DISCARD_BINARY/LOST block without consuming input. No implicit whitespace or CR/LF swallowing. The existing mandatory binary-prefix guard is unchanged.

Permission is a per-byte dispatcher input, not a stored latch. The future dispatcher must qualify the firmware grammar and normal mode, synchronized session, transaction completion rule, command transmission/response sequence (including preceding OK where required), phase and cancellation/deadline state. It must dispatch each token immediately, recompute permission before offering another byte, and revoke it after a prompt. Reusing stale true permission could recognize a duplicate prompt; the primitive does not enforce transaction identity. A PROMPT token is not a transaction completion or sufficient proof to send payload. No actual dispatcher, TX or RX executor is implemented. No binary data is interpreted by this text primitive. Caller must account for consumed bytes as in P01.

ESP-AT 2.3 ESP8266 documentation specifies OK followed by `>` for normal CIPSEND set command, with the module ready for serial payload. It also documents `>` in passthrough/other modes, so the byte alone is insufficient to identify mode. The strict single-octet prompt and no implicit suffix swallowing are design choices, not a verified wire transcript for every firmware. Any suffix grammar must be qualified from versioned captures; spaces are currently text. The synthetic transcript is not evidence of exact firmware CR/LF layout. Future dispatcher must handle uncertain/late responses and prevent payload TX or new AT after loss of synchronization.

## Verification

Reproduce with `./run_p02_review.sh`. GCC 14.2.0 and Clang 17 strict C11, ASan/UBSan nonrecovering. P01 and P02 each passed six targeted builds (default, minimal, full x two compilers). Each P02 execution covers 512 octet/permission combinations, 80 state/length/CR/permission geometries including invalid length and full storage, and 256 partitions of a synthetic nine-byte transcript. Also checks exact one-byte prompt with zero-length result, unchanged context/storage, permission revocation and duplicate rejection, both data prefix guards while permission is armed, and no implicit space/CRLF swallowing. P01 tests retained with false permission. Default CMake/CTest 18 per compiler (36 total, includes optional-feature-excluded programs); four independent headers per compiler (8 checks); six minimal/full freestanding syntax checks on AVR, Cortex-M0+ and RV32IMAC. No full optional regression matrix rerun locally, no target link, hardware, stack/WCET or complete protocol validation. See test-results.txt.

References:
- https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html#at-cipsend-send-data-in-the-normal-transmission-mode-or-wi-fi-passthrough-mode
- https://github.com/sajjadiam/DRV8701_lib/blob/main/docs/CODING_GUIDELINES.md

Next: P03 bounded decimal parsing for length/link/port fields, then qualified data header grammar. No push until owner approves P02.
