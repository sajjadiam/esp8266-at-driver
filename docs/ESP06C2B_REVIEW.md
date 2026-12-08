# ESP-06C2B — Fault and epoch evidence

Baseline 6ffdbc3c74adc4bd662b822fe01da5e99ded9360. Extend schema 1 with case-specific ordered normalized events;
existing HIL-01/07/08/09 traces remain valid. Five new validators, nine of
fourteen total. No hardware control or capture decoder. The original common
sequence is documented in ESP06C2A_REVIEW.md. For these five cases begin is
scenario admission (before fault injection); deadline includes injection,
containment and recovery. All case events before ready retain old session.

Insert after begin, in this order:
- HIL-03: rx_overflow(capacity, queued_before, offered, accepted, lost),
  fault_latched(status=DATA_LOSS, synchronized=false).
  The isolated producer call accepts min(offered, capacity-queued_before);
  lost = offered-accepted > 0. No concurrent consumer during observation.
- HIL-04: partial_tx(transaction, requested, accepted, wire_bytes),
  fault_latched(status UART or DATA_LOSS, synchronized=false),
  terminal_unknown(transaction, outcome=UNKNOWN), result_taken(transaction).
  Require 0 < accepted < requested, 0 <= wire_bytes <= accepted. This covers
  one positive partial acceptance followed by a transport fault, not every
  cancellation or partial physical wire case. Result must be taken before
  recovery. Counts concern the selected isolated TX operation.
- HIL-05: dma_error(transaction, batch_bytes, wire_bytes), same fault_latched,
  terminal_unknown and result_taken. Hardware error is independently observed;
  wire bytes may be zero through batch length, not inferred from DMA TC.
- HIL-06: tx_busy(pending_bytes, active_batch boolean), abort_accepted,
  dma_retired, uart_retired(fifo_empty=true, shifter_idle=true).
  All precede common tx_idle; abort acceptance and DMA retirement alone
  cannot establish UART idle. This scenario targets a DMA/abort port.
- HIL-10: old_rx_pending(epoch, queued_bytes), fault_latched(DATA_LOSS,
  synchronized=false). Also insert epoch_rearmed(old_epoch, new_epoch,
  discarded_bytes, old_callbacks_pending) immediately after rx_retired,
  and fresh_rx(epoch, old_bytes_delivered) after boot_qualified.
  Require new_epoch=old_epoch+1, exact discard count, no old callbacks and
  no stale data delivered. This covers a controlled, isolated stale-RX
  fixture, not arbitrary asynchronous traffic. Counters are uint32-bounded.

Every added event also has kind, t_us, session. Evidence names are normalized
labels, not C enum names; UART/DATA_LOSS map to ESP8266_ERROR_UART/DATA_LOSS.
All claims must be grounded in raw capture plus board instrumentation.
SHA-256 links the capture file but does not authenticate the claims. No
hardware PASS is claimed by this commit; model stays NOT_RUN. No independent
check of physical timing instrumentation, old callback absence, DMA state
or fault injection apparatus. Tests add five positive cases, seventeen
contradictory mutations and missing physical retirement; existing CI calls
the test file. CI for this change pending. Remaining HIL-02/11/12/13/14.
