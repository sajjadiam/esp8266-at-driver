# ESP-03 T08C3B — Bounded GMR transport

Baseline: 569ef27d577b95e7b68e4eb118211a592f246577. T08C3A GitHub Actions run 47682850549 completed successfully.

AT and GMR share the pre-profile transport engine. GMR requires completed AT in the same admission. It sends exactly eight bytes AT+GMR CR LF with bounded partial acceptance; does not renew overall deadline, clear TX uncertainty, publish the candidate or select a profile. RX preflight rejects unowned bytes before transmission. Canonical echo only. One complete GMR line per step bounds additional metadata processing; retained RX is preserved. Errors invalidate candidate and require immediate containment by executor.

The command workspace is exclusively reused for exact GMR transcript until profile qualification. Caller must allocate enough capacity for metadata including CR/LF and ensure all workspaces are disjoint. Existing init/start minimum capacity does not guarantee transcript fits. Overflow fails closed without truncation. No new fixed transcript array, heap, public function or build option. GMR context and transport phase/offset enlarge handle; ABI size not measured. Recompile all translation units.

New tests: 384 sequential AT/GMR combinations (3 owners x 2 clock origins x 8 TX budgets x 4 RX budgets x 2 echo modes), plus premature response, missing fields, insufficient identity storage, UART fault, partial TX error, deadline and containment cases. Registered in CMake and run_tests.sh. These are authored scenarios, not confirmed passes until new CI completes. No HIL or target measurements. Next: exact profile qualification, session commit and executor integration.
