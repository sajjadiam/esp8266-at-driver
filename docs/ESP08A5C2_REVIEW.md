# ESP-08A5C2 — Server parent result across physical recovery

Baseline d4de910c722eddcc77371189822b89bea3924680. Extend the existing public bootstrap fixture rather than
constructing a second recovery implementation. The fixture uses synthetic
ESP-AT profile rules for the private server planner; production profile
capabilities remain unchanged.

Six process-level cases: queued parent, partially transmitted QUERY, and
confirmed listener setup; each with a normal or wrapping clock. After
injecting RX overrun, require original parent status and outcome, empty
public child mailbox, actual reset/boot/GMR recovery to a new session, old
listener invalidation, unread result admission exclusion, exact old session
and first child correlation, and once-only consumption. The completed
operation stays SUCCEEDED even if a subsequent fault invalidates its listener.

The existing physical recovery fixture runs the real reset admission and
bootstrap executor with simulated port callbacks. This is host verification,
not HIL, and does not qualify a production TCP server firmware profile.
No production source, API, memory layout or feature mask change in this
increment. CI required before claiming test success.
