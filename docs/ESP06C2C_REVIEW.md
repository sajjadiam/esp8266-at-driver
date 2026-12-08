# ESP-06C2C — Network and performance evidence

Baseline 1ab60ed09ca429d89f72525fb106231bab91feee. Extend schema 1 with all five remaining scenario checkers.
No change to the driver, hardware or dependencies. The earlier nine event
sequences remain accepted. All cases share the physical bootstrap sequence.
HIL-02/12/13/14 start at session zero; HIL-11 starts at an existing session
and records loss before physical recovery. After READY every appended event
must retain the new session. deadline_us covers the entire scenario;
duration_us remains bootstrap/recovery duration, scenario_duration_us includes
post-READY evidence. All fields below are in addition to kind, t_us, session.

- HIL-02: insert identity_policy(expected_identity_sha256) after begin.
  Expected hash must come from the independently approved exact GMR profile
  identity bytes, fixed before the test. Compare with gmr_ok identity_sha256.
  No GMR parsing or authentication of the operator's expected digest.
- HIL-11: insert wifi_lost(ip_valid=false, connected=false) after begin.
  Append wifi_join_begin(max_join_us), wifi_connected, wifi_got_ip,
  wifi_probe(peer_verified=true, tx_bytes>0, rx_bytes>0) after READY.
  Ordered observations, join-to-IP deadline, positive bidirectional peer
  traffic. This is explicit reconnect after recovery, not autonomous roaming.
- HIL-12: append tcp_integrity then udp_integrity. Each has tx_bytes,
  peer_rx_bytes, rx_bytes, peer_tx_bytes (positive), plus tx_sha256,
  peer_rx_sha256, rx_sha256, peer_tx_sha256. Compare opposite endpoint counts
  and hashes. For TCP hash the ordered application byte stream; for UDP hash
  the ordered sequence of datagrams each prefixed by its 4-byte big-endian
  payload length, not a concatenated stream. Byte counts exclude prefixes.
  UDP additionally has tx_datagrams, peer_rx_datagrams, rx_datagrams,
  peer_tx_datagrams; positive matching counts, nonempty datagrams only.
  Use an isolated deterministic test peer and retain expected and received
  payloads in raw evidence. No network activity is initiated by the checker.
- HIL-13: append throughput_begin(baud, min_rx_bps, min_tx_bps,
  min_duration_us) and throughput_end(rx_wire_bytes, rx_delivered_bytes,
  tx_accepted_bytes, tx_wire_bytes, rx_sha256, rx_delivered_sha256,
  tx_sha256, tx_wire_sha256, faults=0). Here bps field suffix means **bytes per
  second**, not bits. 8N1 only, isolated full-duplex measurement window;
  queues empty and no in-flight bytes at both endpoints. Count whole payload
  bytes and hash their ordered values. Wire counts must refer to the measured
  payload, not control traffic. Compare rates by integer cross-products;
  require min <= measured <= baud/10 separately in each direction.
- HIL-14: append stability_begin(min_duration_us, min_operations,
  max_service_gap_us) and stability_end(operations, succeeded, faults=0,
  unexpected_resets=0, max_observed_gap_us, synchronized=true).
  All admitted operations complete successfully, sufficient exposure and
  observed maximum service gap within limit. Include all consecutive service
  gaps and interval boundaries in raw evidence; aggregate counters alone
  cannot establish absence of concealed faults. No default duration/operation
  count; board qualification policy supplies independently fixed limits.

Counters and times are bounded integer values, hashes lowercase SHA-256.
Thresholds and expected digests are operator declarations, not authenticated
release policy. Equal hashes establish consistency of declared evidence only.
The tool does not verify physical provenance, decode raw captures, implement
stimulus or test actual hardware. Model evidence stays NOT_RUN. New tests:
five positive cases, 19 contradiction mutations, one whole-scenario deadline
failure. Existing matrix runs these synthetic tests. All 14 scenario types
have structural checkers; actual HIL execution and full release criteria
remain open. CI pending.
