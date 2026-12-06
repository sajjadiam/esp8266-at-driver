# API 16 — next deadline review

API 16 (`esp8266_next_deadline`) owner-approved: select the earliest armed deadline relative to one clock sample using unsigned half-range ordering. Local review: 12 targeted sanitizer executions covering 37,632 injected deadline combinations; 32 default CTest runs and six freestanding syntax checks passed. Full optional regression matrix not rerun locally. No executable process engine, HIL, target link, WCET or stack qualification.

The five mandatory deadline slots and optional auto-recovery slot are collected into a fixed local array. Zero is a valid deadline. A deadline must be strictly within half-range of the sampled clock. No armed deadline returns ERROR_NO_DATA, leaving output unchanged and making no clock call. Earliest means oldest overdue first, then earliest future. Output must be independent of handle and bound storage. Periodic servicing and race-safe wake scheduling remain required.
