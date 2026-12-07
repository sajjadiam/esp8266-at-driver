# ESP-04C3A — Fixed-peer UDP lifecycle and endpoint qualification

Baseline: 723f7a216918f00accb80d6180469798cefb6558. Extend the typed network path without a second executor. UDP admission requires explicit UDP and UDP_DATAGRAM capabilities in the exact matched profile and observed active RX; CONNECT alone is not evidence of packet preservation. A successful owned CONNECT then OK authorizes the profile-declared UDP contract for the session. No default profile is promoted by this change. Unknown capability, passive RX, or missing datagram storage rejects admission.

Use documented default fixed peer (mode 0), or append the requested local port and explicit mode 0. No destination override, local IP binding, IPv6 or UDP transmit implementation in this commit. Requested endpoints do not become observed socket metadata. CIPDINFO=1 is an exact typed/allowlisted set command, UDP active RX only at a pristine proven empty table. Publish only after uncontested terminal OK. TCP opening retains the prior CIPDINFO=0 requirement. A closed UDP slot cannot be reused until every descriptor (including zero-length packets) is consumed.

Integration tests exercise real bootstrap and typed qualification, DINFO error/OK, missing profile attestation, single/multi connect and close, zero-length datagram drain and stale generation across RX/TX budgets. Compile guards extend lifecycle to UDP-only configurations. ABI changes for UDP-only transaction context. No new configuration macro or allocation. Host CI must validate; no hardware evidence of packet preservation.

Reference: ESP8266 ESP-AT v2.2 TCP/IP AT Commands https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
