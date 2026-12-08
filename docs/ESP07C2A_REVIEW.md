# ESP-07C2A — Verification gates
Baseline c664ec3e1c11bc1f8f42c569a8b6068f4ac21425. Add existing parser fuzz campaign (100000 runs, seed 8266, max input 1024, timeout 10 s) and direct undefined-symbol audit to CI. Native GCC/Clang, minimal/default/full, five core and four port TUs. Deny selected allocation, blocking and formatted-I/O references. This is not a full security audit or proof about indirect callbacks. Fuzzing is metamorphic, not an independent grammar oracle. Temporary fuzz corpus is not retained.

Native GCC 15.2 resource evidence from CI 47998123572, job 147246380815:

| Bytes | Minimal | Default | Full |
|---|---:|---:|---:|
| Core text | 27275 | 51806 | 64629 |
| Core data | 408 | 1192 | 1224 |
| Core bss | 0 | 0 | 0 |
| Handle | 688 | 984 | 1280 |
| Largest function frame | 256 | 528 | 624 |

Native object size is not linked target flash, and function frame is not cumulative stack. No HIL or target resource qualification. New CI pending.
