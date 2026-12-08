# ESP-07A3 — Resource inventory

Baseline 8be7fc3c7987d730935516df2b2df144e1e0bf73. Native GCC/Binutils measurement, -Os, freestanding, no
sanitizer instrumentation, no LTO. Three configurations use the same minimal,
default and full definitions as run_tests.sh. Compile all five core and four
optional UART object files separately, report GNU size Berkeley text/data/bss
per object and group totals. Report every GCC .su stack frame and native C
sizeof of selected core and port types; reject unbounded dynamic stack entries.
Record compiler, target, flags, revision and dirty state. Not a linked flash
estimate: text includes read-only data, relocation/unwind contributions may
differ, linker GC, startup, libraries and alignment not modeled. data+bss are
object-level static storage, not total instance RAM; handle and caller buffers
must be budgeted separately. Nested buffered structs already included in outer
IRQ/DMA sizeof; do not double count. .su is per function, not cumulative call
chain, preemption, recursion or interrupt nesting. Native layout executable
requires native compiler. No MCU specified, no fixed byte cap or WCET target.

Run:
    python3 tools/resources/test_resource_report.py
    python3 tools/resources/resource_report.py > resource-report.json

CI runs parser tests and the actual report once before the sanitizer matrix.
No dependency beyond Python 3, GCC, GNU size and git. Report is printed to job
log; not a downloadable CI artifact yet. No runtime source changes. The
buffered rearm erases full RX/TX storage under exclusion, O(RX+TX capacity);
shutdown drains queued TX under exclusion, O(pending TX). Normal transfers
copy O(accepted bytes); IRQ budgets bound writes/observations, DMA RX copies
twice. Do not remove locking or erasure without target evidence; measure
critical-section duration with GPIO/DWT and verify worst-case RX service gap.
No measured MCU timings or hardware qualification. No local execution of this
new repository script before commit.

References:
https://gcc.gnu.org/onlinedocs/gcc/Developer-Options.html
https://sourceware.org/binutils/docs/binutils/size.html
