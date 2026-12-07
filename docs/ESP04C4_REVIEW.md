# ESP-04C4 — UDP send regression and configuration hardening

Baseline 844b608ec0214fc2f736947443e9d85863c17195. Add 16 public lifecycle failure scenarios (eight outcomes in each mux mode) starting from bootstrap and typed fixed-peer UDP open, with wraparound clock in multi mode. Check cancellation before command exposure and after partial payload, prompt/result deadlines, early ERROR, SEND FAIL after full payload, target CLOSED before prompt, and premature SEND OK. Assert exact accepted bytes, absence of confirmed bytes on failure, outcome classification, synchronization/table validity and rejection of reuse after uncertainty. Admission rejects missing UDP_DATAGRAM evidence and zero/oversized sends without changing transaction ID.

Add targeted UDP-only typed builds with no CUSTOM_AT, and with independent copy/stream TX modes. Both GCC and Clang run the existing bootstrap integration under ASan/UBSan and verify UDP send symbol present and stream/raw send symbols absent. Existing complete matrix and freestanding targets remain intact. No production code, ABI or macro changes. CI pending; no HIL claims.

Protocol reference: ESP8266 ESP-AT v2.2 TCP/IP AT Commands https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
