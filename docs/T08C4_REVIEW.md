# ESP-03 T08C4 — Exact firmware profile qualification

Baseline: 6e63d03534ce431e69cf2709c42bbb72a1853e9e (T08C3B). Both GCC and Clang host jobs passed at first observation; the full matrix was still running.

## Design

The internal esp8266_bootstrap_profile_match is a read-only selection primitive. Require completed AT and GMR of the current admission, intact parser framing, exact candidate workspace ownership, a complete ESP8266-marked GMR candidate, and an unexpired overall deadline. No callbacks, clock reads, public result, session mutation or profile publication. Candidate output is disjoint and unchanged on rejection.

Select by policy, then compare the entire retained metadata transcript byte-for-byte, including its order and CR/LF. AUTO and ESP_AT select ESP_AT registry entries; CUSTOM explicitly selects application-provisioned custom descriptors that reuse a compiled ESP-AT grammar. NONOS and custom wire grammars remain unsupported until separately qualified. Multiple eligible exact signatures, including repeated identical pointers, are configuration errors. Validate the unique matched descriptor, compiled grammar, binary release version (not AT library version), command length limit and capability consistency. A grammar is a descriptor assertion from independent qualification, not inferred from the numeric version.

No exact built-in firmware transcript or release hash is present in the repository. Do not invent a built-in identity or use the compiled grammar flag as a firmware fingerprint. An application must provision a trusted immutable registry descriptor tied to its qualified build. Empty registry or no match returns UNSUPPORTED. GMR is self-reported data, not cryptographic attestation. The existing start/recover admissions still allow a compiled candidate with no registry; the later match fails closed.

## Capabilities

The only directly observed evidence is BASE_AT, VERSION_QUERY and NORMAL_MODE. Require these bits to be declared supported in the matched descriptor; other declared optional capabilities are not promoted to known/supported merely on GMR. Build/instance feature consistency is checked using the existing feature validator. Runtime capability discovery and mode qualification are separate; no promise that all requested firmware-dependent options are available. No READY transition or session commit here.

## Cost

O(N * L + R) worst case, with N registry entries, L exact transcript length and R matched descriptor rule count (fixed forms per command). O(1) auxiliary storage; no new handle fields, configuration flags or hardware operations. Registry and transcript lengths are application bounded; match runs synchronously. Caller supplies a fresh time and must recheck the deadline and RX trust before committing. Retained RX tail is not discarded or interpreted by matching; it must be handled at the commit gate.

## Tests

test_profile_match.c uses the real GMR accumulator and synthetic exact descriptors. Covers 3 admission owners x 2 clock origins x 4 selection policies x 2 deadline observations = 48 policy/deadline cases; empty/mismatched registry, single-byte mutation, length mismatch, duplicate identity/pointer, null entry, AT vs Bin version, build-disabled grammar, custom policy, invalid capability masks, insufficient command limit, unknown family and missing Bin, invalid lifecycle and workspace bounds. Confirms no mutation of handle or identity storage and no output mutation on rejection. Registered in CMake and run_tests.sh. These are authored scenarios, not confirmed passes until CI completes. No target linking, WCET measurement or HIL.

## References

- docs/AT_COMPATIBILITY.md (exact build/SDK evidence required; no real module queried)
- docs/T08C3A_REVIEW.md and docs/T08C3B_REVIEW.md
- Espressif ESP8266 ESP-AT v2.3.0.0 Basic AT Commands: https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/Basic_AT_Commands.html
- ESP8266 binary list: https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Binary_Lists/ESP8266_AT_binaries.html

Next: T08C5 session commit gate (RX trust, deadline, generation, unpublished candidate and atomic publication). Runtime network grammar/mode observations and optional capability detection are not established by identity matching.
