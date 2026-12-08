# ESP-08A6A — Non-reused parent transaction identity

Baseline 53386fc37ae5b46bd0d7b02616165f141478f950. The parent consumes one ID from the same monotonic allocator
only after successful admission. START needs five IDs, STOP two. Child IDs
are allocated normally, not prepaid; exclusive parent ownership guarantees
availability. Cancel before any wire exposure never returns the parent ID.
A queued result retains both parent and first possible child identity across
recovery. Cancellation now requires the exact parent ID; stale IDs and private
child IDs cannot target the parent. Public entry points are not enabled yet.

Boundary tests cover final legal START and STOP allocations at UINT32_MAX,
insufficient remaining ID space, duplicate admission, wrong cancellation ID,
and updated recovery correlation. Standalone arithmetic and property tests
were executed locally on the previous helper package with GCC/Clang ASan/UBSan;
integration requires CI. The server-enabled result record grows by one ID.
No heap, rollback or new branch; no HIL claim.
