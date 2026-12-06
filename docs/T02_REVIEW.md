# ESP-03 T02 — Exact response classification

Baseline: approved T01, main `f2dadde98c32f1a367b9230679131fed155f1cb3`. Local T02 pending owner approval. New private response module, test, build integration and review script; all earlier production files and tests unchanged.

## Reference and scope

- ESP-AT ESP8266 2.3: https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html#at-messages
- ESP-AT ESP8266 2.2: https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/index.html#at-messages
- Existing `src/esp8266_parser.h`, `src/esp8266.h`, and DRV8701 coding guidelines.

Exact length-delimited complete LINE tokens only. Fixed table is immutable; no heap, clock, UART, pointer retention, or driver state mutation. Only caller-qualified ESP-AT 2.2/2.3 grammars accepted. FAIL and busy s... are optional explicitly qualified spellings, disabled by default; no claim that both firmware releases emit them. Exact ASCII spellings use the same execution character set assumption as the existing parser. CONNECT/CLOSED require known connection mode; bare tokens map to ID 0 in single mode, multiplexed tokens require one to five decimal digits bounded by max_link_id. Leading zeros within five digits accepted; no signs. Numeric/comma-leading candidates ending in the exact comma-delimited connection suffix with invalid ID or mode are MALFORMED. Other unrecognized lines remain INFORMATION; this is not a guarantee of harmlessness. Unknown mode does not produce a connection ID. No general firmware error-code/Recv-count parser, detailed link reports or AP URCs yet; leave them unclassified for later grammar-specific handling. Unknown firmware bootstrap requires a separate qualified policy. No transaction completion, URC state update, echo handling, reset or late-response attribution here. Token presence is not proof of ownership, and SEND OK is not remote delivery.

## Verification

Run `./run_t02_review.sh`. Six targeted strict C11 ASan/UBSan runs (GCC and Clang, minimal/default/full); both qualified grammar selections, all single-octet replacements of each fixed token, all IDs 0..65536 under limit 4, mode mismatch and UINT16_MAX boundary, unsupported grammar and invalid descriptors. Both default CTest suites (27 each, including optional tests that internally exclude disabled features) passed; 14 independent header checks and six freestanding syntax checks passed. See test-results.txt. No full optional matrix rerun, target linking, HIL, WCET/stack measurement, independent full grammar oracle, or actual transaction executor. Prior review evidence retained separately. Next T03: command transaction execution.
