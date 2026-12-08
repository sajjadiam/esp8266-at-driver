# ESP-08A5C — Durable private parent result

Baseline c93a4034159d18d8bb280291f303955f9cdd0b6a. A one-result mailbox outside the network context retains the
session, first child ID, operation kind, status and certainty. Start/stop cannot
overwrite an unread result; socket operations and recovery are not blocked by
it. A private take consumes once; init/deinit still clear all handle storage.
First-child proven NOT_EXECUTED and locally canceled/expired unadmitted
parents can report NOT_EXECUTED. Other partial failures are conservatively
UNKNOWN; a completed setup/stop is SUCCEEDED only at final confirmation.
Fault latching records the original cause before clearing network state;
restart, table loss and session commit invalidate observations without replacing
an already published result. No automatic replay. First child ID is diagnostic,
not a new public parent transaction ID. Public API and capability remain reserved.

Actual READY executor tests inject UART faults before admission, before TX and
after partial TX; verify private mailbox consumption and result preservation
across unsolicited ready after a completed operation. Successful physical
recovery/new-session path is not yet exercised by these server-specific tests.
Server-enabled handle layout increases; disabled builds are unchanged.
