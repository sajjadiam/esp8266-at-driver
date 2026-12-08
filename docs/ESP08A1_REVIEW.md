# ESP-08A1 — TCP server planning

Baseline: 7377e1c6686da28122d1080287bcfde400339818. No public API or software capability change.

The internal header is compiled only when ESP8266_ENABLE_TCP_SERVER is set.
It produces exact profile-validated query, limit, start, timeout and graceful
stop text, without UART I/O, allocation, callbacks or transaction admission.
The caller must supply disjoint output storage. A failed plan leaves it intact.
An empty local table is not evidence that a remote listener is absent.

Initial policy: ESP-AT ESP8266 2.3 grammar, normal multi-link active RX,
CIPDINFO disabled, exclusive pristine connection table. Reserve stream
storage for every firmware link ID, not only the requested concurrent
server limit. The limit precedes start; timeout follows start. Zero timeout
is explicitly allowed by the protocol but not recommended for deployment.
The server type parameter is omitted on ESP8266. Graceful stop uses
AT+CIPSERVER=0,0; it does not claim that existing accepted sockets are closed.

Next: qualify CIPSERVER? response and absence, reserve inbound ownership
before any START bytes can reach the UART, handle CONNECT before terminal OK,
then publish accepted identity using session/generation. Resolve partial
setup, error, timeout, reset and cancellation without assuming rollback.
For now, do not enable ESP8266_FEATURE_TCP_SERVER in ESP8266_SW_COMPILED.
No production caller of the internal helper has been added.

Host matrix: synthetic profile with exact commands and guarded failure
checks; disabled builds compile the exclusion path. No hardware evidence.
CI results are external to this commit.

Reference: [ESP-AT ESP8266 2.3.0.0 TCP/IP commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html).
