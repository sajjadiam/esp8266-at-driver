# ESP-08A5B — Parent cancellation

Baseline 18cbd7ed6411a035753399ea967c3211c709d56a. The private cancel entry point targets the sole active server
parent, not a child ID or socket operation. Between children it completes
locally without transmitting. With an admitted child it requests deferred
resolution through the existing stop step. Deadline expiry takes precedence.
Child IDs remain inaccessible through the public cancel and result APIs.
Before STOP wire exposure the verified listener remains active; uncertain
STOP invalidates table authority without overwriting socket records or RX.
START cancellation retains the existing conservative containment policy once
inbound ownership has been armed. No replay or automatic rollback.
Tests exercise queued cancellation, child cancellation before and after wire
exposure, repeated requests, public child cancellation rejection, between-child
cancellation, deadline precedence, and three STOP cancellation boundaries.
Private parent result persistence across faults and physical recovery is not
yet qualified. No public API or capability activation, no HIL claim.
