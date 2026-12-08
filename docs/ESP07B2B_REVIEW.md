# ESP-07B2B — Feature inventory and integration examples

Baseline 8cc6cc5bfc3f8da4a3ab4fd9f3448a49d259a4d2. CI 47996897453 passed all jobs; the recovered offline
candidate's seven synthetic tests were rerun locally, 7/7 PASS.
Integrate compiler-evaluated feature projection and owner example
into run_tests.sh; actual repository runs pending.

## Feature audit

32 user switches, plus derived NETWORK; 27 capability bits, five build-only
switches. Eight configurations on both GCC and Clang: default, minimal,
full, udp, tls, no_table, typed_network, server_reserved. Check Boolean
macro values, unique single-bit constants, compiled mask against the
reviewed projection, bit-number invariance across modes and TCP_SERVER
exclusion. New or removed switches require review. Report native toolchain,
revision, dirty state, masks, constants and findings. NETWORK is inventoried,
not independently proved. This checks consistency, not implementation
coverage or bit ABI stability against previous releases. Other incomplete
features may still have mask bits; see COMMAND_COVERAGE.md before claiming
support.

```sh
PYTHONDONTWRITEBYTECODE=1 python3 tools/features/test_feature_audit.py -v
PYTHONDONTWRITEBYTECODE=1 python3 tools/features/feature_audit.py --root . --cc gcc
PYTHONDONTWRITEBYTECODE=1 python3 tools/features/feature_audit.py --root . --cc clang
```

Exit 0 = consistency pass, 1 = findings, 2 = input/compiler error.

## Integration

examples/owner_service.c is a bounded service-pass example, not a board
driver. It checks the mailbox even if process fails. Application consumes
the terminal result before reusing report, handles fault policy, optional
events and admission separately. Never replay UNKNOWN outcomes.

- Bare-metal: periodic main-loop service; bound service interval.
- RTOS: sole owner task, counted or latched notification and bounded
  timeout; use atomic wait protocol, not check-then-sleep.
- IRQ: non-reentrant UART service, no core calls in ISR, physical TX
  completion evidence and disjoint buffers.
- DMA: qualified producer snapshots, cache coherency and physical TX
  retirement. HT/TC/IDLE are service hints only.
- Recovery: bind outer descriptor, retire old producer epoch while inactive,
  rearm before release, independently qualify normal AT boot.

Budget 64 RX / 32 TX / 4 transitions is illustrative. Compile owner example
in all seven sanitizer matrix configurations with GCC and Clang. No new
MCU or RTOS-specific register code, no target/HIL evidence, no core ABI
change. See PORTING_GUIDE.md and test_port_integration.c for more complete
modeled lifecycle. No release tag.
