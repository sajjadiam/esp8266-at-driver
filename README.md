# ESP8266 AT Driver

Portable, asynchronous, non-blocking ESP8266 AT driver in ISO C11 for MCU-independent embedded systems.

## Project status

**ESP-00 — Research and Architecture.** This repository is being initialized for a new implementation. No driver implementation, supported firmware profile, hardware compatibility, or test result is claimed yet.

## Design goals

- MCU-independent portable core with an application-owned UART and timebase backend.
- Cooperative, asynchronous, non-blocking execution for bare-metal and RTOS environments.
- Static, caller-owned memory and multi-instance support.
- Configurable hardware capabilities, firmware profiles, and optional software features.
- Binary-safe streaming AT parser, bounded transaction processing, and explicit error and recovery contracts.
- Host-side verification before hardware validation.

UART and a timebase are intended to be the only mandatory hardware interfaces; reset, enable, power control, and hardware flow control are optional capabilities.

## Initial scope

The initial design targets normal AT mode on ESP8266 modules. Wi-Fi management, TCP/UDP transport, and firmware-specific features will be introduced incrementally after architecture review and compatibility analysis. The core will not depend on a vendor HAL, a specific MCU, or an RTOS.

## References

- [Espressif ESP-AT documentation for ESP8266 (release v2.3.0.0)](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/)
- [Espressif ESP-AT repository](https://github.com/espressif/esp-at)
- [THVD1450 driver — architectural reference](https://github.com/sajjadiam/thvd1450-driver)

## Development

Development takes place on `main`. The architecture and public contracts must be reviewed before implementation. Release tags require explicit approval.

Planned license: MIT. The license file will be added before distribution of the new implementation.
