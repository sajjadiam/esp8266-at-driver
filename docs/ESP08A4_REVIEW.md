# ESP-08A4 — Accepted TCP socket routing

Baseline: b51a6bfd87bba4278101f6987b6a7948d59eca67, CI #86 success. Typed send and close receive a private
permit only for a qualified accepted socket in a fully configured listener
or a proven graceful stop. Public server capability remains reserved.
The same listener/identity proof is enforced in the send transaction
engine and in public reads. Raw commands, outbound connect, probes and
mode changes remain blocked in the exclusive server session.

Close captures the full connection identity and checks it against the
record on CLOSED and terminal response. Other accepted-link URCs can
proceed during close. A reconnect of the closing ID before terminal
completion is ambiguous and fails closed; no post-CLOSED frame may be
assigned to the old socket. The existing policy preserves unread bytes
and does not promise automatic admission after a reuse conflict.

The real process fixture exercises typed borrowed send, incoming data
and another accepted socket during send, interleaved CLOSED during
close, reading buffered bytes from a closed socket, stale handles,
blocked outgoing/probe, and same-ID close/reconnect ambiguity.
CI on this increment is pending. STOP execution, public parent result
and cancellation, physical recovery and HIL remain subsequent work.
