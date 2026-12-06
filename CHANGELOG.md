# Changelog

## Unreleased

- ESP-00: proposed requirements, architecture, port/API contracts, initial documentation-based firmware matrix and verification plan.
- ESP-00 architecture approved by owner on 2026-12-05.
- ESP-01: C11 typed instance, mandatory/optional port, capability and config validation, wrap-safe time helpers, bounded status-only fault polling, optional diagnostics, mock tests and CMake/CI.
- Local infrastructure tests pass; no AT protocol, release or hardware support claim.

- ESP-01 review increment (2026-12-06): owner-approved public/config/port headers and API 01/02 implementation, including mandatory TX quiescence tracking. Other APIs remain unimplemented; old status-only process prototype and incompatible test harness superseded.
- Updated CMake and CI to test the approved init/deinit scope; no release or hardware qualification claim.
