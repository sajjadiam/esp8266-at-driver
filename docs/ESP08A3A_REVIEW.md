# ESP-08A3A — Inbound ownership and URC integration

Baseline: b9bb0e815f256f548727defbf5a6fe3f7bc293cc. The actual URC dispatcher can now allocate a TCP accepted
record in a qualified, exclusive listener window. The listener state is
embedded only in server-enabled builds; their handle layout changes. No
public server API or compiled server capability is enabled. The production
executor still does not establish the listener window; tests inject it.

CONNECT only carries a link ID, not transport, role or endpoint evidence.
The implementation therefore requires an exclusive server, qualified profile,
multi-link active RX, CIPDINFO off and known table. START binding alone is
not enough: the correlated child must have possible wire exposure.
No new socket after confirmed STOP. Existing CLOSED still routes normally.
An unowned/contradictory link invalidates table authority without replacing
records. Generation cannot wrap, and buffered/pending/lost RX or an active
binary frame blocks reuse. Optional events do not own socket lifetimes.
The 5-link upper bound is specific to the target ESP8266 grammar.
The caller-owned table is validated by normal init; this is not a defense
against concurrent application mutation of bound storage.

Remaining: executor admission and parent deadline, exact setup/stop result
correlation, exclusion of conflicting client/raw/Wi-Fi operations,
full process-level CONNECT/+IPD ordering tests, reset and recovery.
No HIL or new CI result is asserted by this commit.

Reference: [ESP-AT ESP8266 2.3.0.0 active reports](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html#at-messages).
