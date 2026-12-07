# T09 — Public lifecycle and prompt/payload integration

Baseline 17e3bfe5b8cf832cf2050a94aa260679b1f8db26; T08C6D3 CI 47799931412 completed successfully.

## Coverage

Extend existing bootstrap tests with 32 public lifecycle sequences (4 RX budgets x 4 TX budgets x 2 clock origins). Actual init/start/process, exact GMR qualification, independent TX retirement, build_command/submit/take_result, second command interrupted by UART data loss, recovery blocked by unread terminal result, result consumption, physical recovery, fresh session generation, third transaction and deinit. No fabricated READY state or direct lifecycle mutation by the test. The fake backend resets its capture interval between operations; it is not a physical UART implementation.

Extend existing T04 send tests with 32 process-driven sequences per compiled TX mode (4 RX budgets x 4 TX budgets x 2 send outcomes). Synthetic qualified connection and capability evidence remain necessary until network qualification is implemented. Exercise borrowed, copy and stream modes when enabled, fragmented preliminary OK and prompt, binary payload containing NUL and control bytes, partial TX acceptance, SEND OK/FAIL, accepted vs confirmed byte accounting, terminal exactly-once and synchronization outcome. No direct prompt/response primitive calls in these new cases. All existing tests remain registered; no source ABI or config changes.

## Limits

These tests exercise portable core behavior with deterministic host callbacks, not hardware timing or actual ESP-AT releases. No full binary RX routing, Wi-Fi/network negotiation, real profile identity or board backend is supplied. CI of this commit still needs verification. T09 completion requires passing all host and configuration jobs. Continue with qualified network RX/TX integration and public Wi-Fi/transport APIs.

## CI regression correction

Run 47800657170 failed in all three jobs at setup_policy/esp8266_init. Enabling CUSTOM_AT in the full lifecycle fixture requires nonzero prompt_ms and send_result_ms under esp8266_timeouts_valid, even for this AT-only scenario. Supply both in the fixture; keep production validation and all assertions unchanged. Fresh CI required.

Run 47806374575 then failed in the shared step helper: the physical recovery one-callback/no-RX invariant had incorrectly been applied to READY idle retirement. READY intentionally performs a positive-capacity empty RX observation before the independent idle query. Split the assertion by pre-step lifecycle: retain the original no-RX/no-TX rule for physical/bootstrap paths; require exactly one empty RX observation, no TX, no actuator and no abort for READY retirement. No production changes.
