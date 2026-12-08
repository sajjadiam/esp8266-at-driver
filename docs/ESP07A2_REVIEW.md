# ESP-07A2 — Recovery transition and ownership audit

Baseline 4b5bffb1a76aad89854e469eb3147cbb2ca2e876. Scoped manual review of physical decorator, IRQ and DMA
ownership. Two recovery issues corrected: prior ONLINE could remain open on
BUSY abort/inactivation, and successful boot hook followed by BUSY status/idle
could fail recovery rather than wait; repeating the hook would risk consuming
new command bytes. Add QUIESCING and BOOT_PROVEN states (append enum values,
no structure layout change), preserve existing enum values. Close ordinary
UART traffic before abort/assert attempt; BUSY does not claim physical
transition. Failed idle observation invalidates software gate. Reject abort
in INACTIVE/RETIRED. Cache boot proof within the current physical epoch,
retry final status/idle without replay, invalidate on observed fault.
Seven modeled scenarios cover pre/post-proof BUSY, idle BUSY, fault after
proof, pending abort/control/idle, idle ERROR and subsequent fresh epoch.
Existing tests remain. No guarantee against violated caller serialization,
ISR reentrancy, incorrect hardware hooks, actual DMA cache/timing or multicore
races. No whole-core state-space proof, no HIL. CI pending.
