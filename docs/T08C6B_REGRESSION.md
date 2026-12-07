# T08C6B regression correction

CI run 47772377261 failed in GCC, Clang and configuration matrix at test_ready_process.c:226, expected ERROR_PROTOCOL on unqualified +IPD input. Each default host job passed 41/42 tests.

Root cause: esp8266_parser_dispatch changes TEXT to HEADER on a recognized data prefix, arms the header deadline and translates the token to MORE. The READY executor previously checked parser state only before its loop, allowing header interpretation without qualified network grammar. Check parser state after every successful octet dispatch, before MORE continuation; reject HEADER immediately as ERROR_PROTOCOL with PARSER source. No change to parser primitive or failing assertion. This deliberately does not implement binary data routing.

Regression: both +IPD and +CIPRECVDATA, 16 RX budgets and idle/active ownership (64 cases); check prefix-only interpretation, no TX, LOST parser, disarmed frame deadline and mailbox outcome. RX copy can already contain trailing bytes; those bytes are quarantined by containment, not interpreted.

Additional review finding: has_pending previously omitted independent TX retirement in READY when no transaction is reserved. Include this eligible work (declared TX quiescence and idle callback, synchronized and no fault); without the capability no new busy polling is introduced. Test before and after independent retirement in all existing 128 standard command sequences.

No new API, macro, fields or allocation. New CI pending at creation. Software reset and retry remain deferred until regression gate is green.
