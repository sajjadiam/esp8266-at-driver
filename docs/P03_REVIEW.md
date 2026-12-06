# ESP-02 P03 — Bounded decimal accumulation

Baseline: approved P02, main commit 1f8a72cf4f4bdb2ea089b92416dd6bb8548dffa0. P03 remains local pending approval.

The internal decimal step accepts one ASCII digit into a caller-owned uint32_t accumulator with an inclusive field-specific maximum. Invalid input and overflow leave the accumulator unchanged. The guard checks digit <= maximum before subtracting and tests value <= (maximum - digit)/10 before multiplication. No signed conversion, allocation, NUL terminator, or library parser. The function does not consume delimiters, enforce nonempty fields, or track digit count; P04 must enforce those grammar constraints, including bounded leading zeros. No context or public API layout change. Zero is accepted when the field limit permits it; semantic restrictions belong to the header grammar. No network execution yet.

Verification: run ./run_p03_review.sh. Six targeted decimal runs, each covering 10,752 byte/value/limit combinations against a uint64_t host oracle plus maximum-value sequence and NULL checks. Six targeted P01 and six targeted P02 regressions. Default CTest: 19 tests per compiler. Strict C11 ASan/UBSan, GCC and Clang; independent headers and six freestanding syntax checks. Full optional matrix not rerun. No target link, hardware, WCET or stack measurement. See test-results.txt.

Next: P04 active +IPD header grammar; enforce digit counts and field semantics separately from arithmetic.
