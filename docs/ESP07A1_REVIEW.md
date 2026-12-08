# ESP-07A1 — Declared byte-span isolation audit

Baseline bdf4e97c4cf4065486f0534a281aab3fc48dea5a. Scoped manual memory-safety review of workspace/admission
and buffered, IRQ and DMA initializer geometry. Existing code rejected equal
base addresses but accepted partial overlaps, despite disjoint-storage caller
preconditions. Such invalid configurations could corrupt commands, parser
bytes, DMA scratch or queue metadata. Add internal constant-time range check
using ordered uintptr_t differences rather than pointer relational comparison
or end-address addition. Check declared last-byte representability first.
Assumption: flat byte-addressed RAM, integer addresses preserve order/distance
(host, ARM, RISC-V, AVR data space); C itself does not guarantee this. If
UINTPTR_MAX unavailable, only equal-base rejection is performed. No proof of
object allocation size, actual lifetime, alignment, accessible RAM, DMA cache
line isolation or ownership across instances. Caller preconditions unchanged.
Core workspace and transaction span checks, port buffers against each other
and port instance object; exact command-workspace in-place base remains allowed.
Not a comprehensive overlap check of all descriptors, connection/event storage,
output objects or build_command (these retain documented caller preconditions).
No public API or ABI changes. Tests extend init and submit atomic rejection,
exact-base in-place acceptance, adjacent buffers and partial overlap rejection
in all three port init paths. CI pending. No claim of full security audit,
target execution or complete UB elimination.

References:
https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/rules/arrays-arr/arr36-c/
https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/rules/integers-int/int36-c/
