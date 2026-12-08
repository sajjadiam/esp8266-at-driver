# ESP-08A2 — Internal TCP listener transition model

Baseline: 1e892d5d448bbb238ffd9ac7606f21fc0d6acd4a. No public API, instance layout or software mask change.

The model is deliberately pure: it is not connected to the driver executor.
It separates listener observation, setup progress and inbound containment.
Only exact +CIPSERVER:0 plus correlated successful terminal evidence can
authorize SET MAXCONN. Duplicate, truncated or missing evidence blocks setup.
An enabled response is never adopted; optional suffix fields are not qualified.

Each child command is selected from an immutable plan, admitted by the future
executor, and bound to its session and strictly increasing transaction ID
before any UART processing. Binding START arms inbound containment before
possible wire exposure. No interleaving callbacks or process calls allowed.
Late or foreign results cannot advance the state. Session loss invalidates
observations without releasing containment. Failure after START is UNKNOWN,
even for NOT_EXECUTED, pending a future verified recovery policy.

Graceful STOP keeps accepted connections and containment. Restart and client
coexistence remain deliberately disabled in this model; draining and proven
new session initialization are separate future concerns. A successful child
command does not prove complete setup or socket ownership.

The next increment must connect the model to the actual executor, enforce
an exclusive parent operation and overall deadline, revalidate parser and
session boundaries, and handle URCs before START TX. Do not expose a server
capability or API until those conditions and RX/TX routing are tested.

Tests cover exact absence, missing/duplicate/malformed evidence, active
listener refusal, stale IDs/session, all five child phases with four
non-success outcome combinations, pre-wire containment, graceful stop
and invalidation. Tests are synthetic model evidence, not HIL evidence.

Reference: [ESP8266 ESP-AT 2.3 TCP/IP commands](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html).
