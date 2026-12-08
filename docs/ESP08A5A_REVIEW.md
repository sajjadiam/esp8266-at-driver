# ESP-08A5A — Graceful listener stop

Baseline 3caa42975d38cea5be19c042e941c597df307a2b, CI #87 passed. Internal stop admission uses the existing
immutable STOP command and parent scheduler. Confirmed STOP preserves socket
identities, RX storage and exclusive containment. A deadline before admission
or a correlated NOT_EXECUTED child leaves the listener active. Uncertain
wire outcome still fails closed. No public API or capability activation.
Tests use actual process with fragmented transport, successful stop, buffered
read after stop, duplicate stop rejection and two pre-wire timeout boundaries.
Parent cancellation and recovery result retention are separate follow-up work.
No HIL or new CI success claimed.
