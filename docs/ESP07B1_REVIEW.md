# ESP-07B1 — Public API audit

Baseline d6e6596d3d85e3c71fa408b7bcc24eafa694543f; resource audit CI run 47994156895 succeeded. Recover the
offline v2 candidate and integrate it into the existing matrix. Native
Clang JSON AST inventories external esp8266_ functions in five public
headers, including transitive declarations but excluding static helpers.
Independent compilation and GNU nm inventory definitions across five core
and four optional port translation units. Seven modes match principal
run_tests.sh configurations: default, minimal, full, udp, tls, no_table,
typed_network. Missing definitions, disabled exports of known public APIs
and duplicate function definitions fail the audit. Other external functions
are reported separately. Forced umbrella-header inclusion checks type
compatibility even where implementation omitted its own public header.
The original unmodified compilation remains the symbol authority. A typed
volatile function-pointer consumer references every declared public function
and links all objects; no driver function is called. Compiler/link errors
fail the audit. Report includes Git revision, dirty state, toolchain,
configuration flags, signatures and defining files.

Run:
    PYTHONDONTWRITEBYTECODE=1 python3 tools/api/test_api_audit.py -v
    PYTHONDONTWRITEBYTECODE=1 python3 tools/api/api_audit.py --root . > api-report.json

Exit 0 = scoped checks pass; 1 = symbol findings; 2 = tool/input error.
Nine synthetic tests passed locally after restoring the offline package;
actual repository audit runs in CI and is pending at commit time.
No core ABI or public interface changes. Limitations: native ELF/Clang
specific; __typeof__ is a compiler extension in the generated probe.
All-object linking is stricter than selective archive linking. This does
not prove calling conventions on MCU targets, discover APIs absent from all
selected headers and configurations, prove behavioral contracts, validate
data symbols or reconcile the original AT command coverage list. No HIL.

References:
https://clang.llvm.org/docs/IntroductionToTheClangAST.html
https://sourceware.org/binutils/docs/binutils/nm.html
