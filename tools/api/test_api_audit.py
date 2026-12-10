"""Exercise actual Clang and GNU nm against controlled synthetic C sources."""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from api_audit import HEADERS, SOURCES, callback_arity, findings, inventory

HEADER = """#ifndef DEMO_H
#define DEMO_H
#include "nested.h"
int esp8266_always(void);
#if FEATURE
int esp8266_optional(int value);
#endif
static inline int esp8266_local(void) { return 7; }
#endif
"""
NESTED = "int esp8266_nested(void);\n"
SOURCE = """#include "demo.h"
int esp8266_always(void) { return esp8266_local(); }
int esp8266_nested(void) { return 1; }
#if FEATURE
int esp8266_optional(int value) { return value; }
#endif
int esp8266_internal(void) { return 2; }
"""


class ApiAuditTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / "src").mkdir()
        (self.root / "ports").mkdir()
        (self.root / "src/demo.h").write_text(HEADER)
        (self.root / "src/nested.h").write_text(NESTED)
        (self.root / "src/demo.c").write_text(SOURCE)
        self.index = 0

    def measure(self, enabled: bool, extra: tuple[str, ...] = ()) -> dict:
        self.index += 1
        work = self.root / str(self.index)
        work.mkdir()
        return inventory(self.root, "clang", "nm", [f"-DFEATURE={int(enabled)}"],
                         work, ("src/demo.h",), ("src/demo.c", *extra))

    def test_feature_matrix_and_internal_symbols(self) -> None:
        off, on = self.measure(False), self.measure(True)
        result = findings({"off": off, "on": on})
        self.assertIn("esp8266_nested", on["declarations"])
        self.assertNotIn("esp8266_local", on["declarations"])
        self.assertEqual(result["off"]["disabled_exports"], [])
        self.assertEqual(result["on"]["missing_definitions"], [])
        self.assertEqual(result["on"]["other_external_functions"], ["esp8266_internal"])

    def test_parameter_limits_and_callback_exceptions(self) -> None:
        header = self.root / "src/demo.h"
        header.write_text(HEADER.removesuffix("#endif\n") + """
int esp8266_public_wide(int a, int b, int c, int d);
static inline int esp8266_inline_wide(int a, int b, int c, int d, int e)
{ return a + b + c + d + e; }
typedef int (*esp8266_rx_callback_t)(int, int, int, int);
typedef int (*esp8266_new_callback_t)(int, int, int, int);
typedef struct {
    int (*wide)(int, int, int, int);
} esp8266_ops_t;
#endif
""")
        (self.root / "src/demo.c").write_text(SOURCE + """
int esp8266_public_wide(int a, int b, int c, int d)
{ return a + b + c + d; }
static int esp8266_private_wide(int a, int b, int c, int d, int e)
{ return a + b + c + d + e; }
int esp8266_internal_user(void)
{ return esp8266_private_wide(1, 2, 3, 4, 5); }
#if FEATURE
int esp8266_feature_wide(int a, int b, int c, int d, int e)
{ return a + b + c + d + e; }
#endif
""")
        off, on = self.measure(False), self.measure(True)
        audit = on["parameter_audit"]
        self.assertEqual(audit["callback_exceptions"], ["esp8266_rx_callback_t"])
        violations = {item["name"]: item for item in audit["violations"]}
        self.assertEqual(set(violations), {
            "esp8266_public_wide", "esp8266_inline_wide",
            "esp8266_private_wide", "esp8266_feature_wide",
            "esp8266_new_callback_t", "wide",
        })
        self.assertEqual(violations["esp8266_public_wide"]["limit"], 3)
        self.assertEqual(violations["esp8266_private_wide"]["limit"], 4)
        self.assertNotIn("esp8266_feature_wide",
                         {v["name"] for v in off["parameter_audit"]["violations"]})
        self.assertEqual(findings({"on": on})["on"]["parameter_violations"],
                         audit["violations"])

    def test_callback_nested_type(self) -> None:
        self.assertEqual(callback_arity("int (*)(int, void (*)(int, int))"), 2)
        self.assertEqual(callback_arity("int (*)(void)"), 0)
        self.assertIsNone(callback_arity("int (*)[4]"))
        with self.assertRaises(ValueError):
            callback_arity("int (*)(int, ...)")

    def test_missing_definition(self) -> None:
        (self.root / "src/demo.c").write_text(SOURCE.replace(
            "int esp8266_optional(int value) { return value; }", ""))
        result = findings({"on": self.measure(True)})
        self.assertEqual(result["on"]["missing_definitions"], ["esp8266_optional"])

    def test_disabled_export(self) -> None:
        (self.root / "src/demo.c").write_text(SOURCE.replace(
            "#if FEATURE\nint esp8266_optional(int value) { return value; }\n#endif",
            "int esp8266_optional(int value) { return value; }"))
        result = findings({"off": self.measure(False), "on": self.measure(True)})
        self.assertEqual(result["off"]["disabled_exports"], ["esp8266_optional"])

    def test_duplicate_definition(self) -> None:
        (self.root / "src/duplicate.c").write_text(
            "int esp8266_always(void) { return 99; }\n")
        result = findings({"on": self.measure(True, ("src/duplicate.c",))})
        self.assertEqual(result["on"]["duplicate_definitions"]["esp8266_always"],
                         ["src/demo.c", "src/duplicate.c"])

    def test_complete_cli_matrix(self) -> None:
        config = self.root / "src/esp8266_config.h"
        config.write_text("#ifndef ESP8266_ENABLE_CUSTOM_AT\n"
                          "#define ESP8266_ENABLE_CUSTOM_AT 1\n#endif\n")
        (self.root / HEADERS[0]).write_text(
            '#include "esp8266_config.h"\n'
            'int esp8266_base(void);\n'
            '#if ESP8266_ENABLE_CUSTOM_AT\n'
            'int esp8266_custom(void);\n#endif\n')
        for header in HEADERS[1:]:
            (self.root / header).write_text('#include "esp8266.h"\n')
        (self.root / SOURCES[0]).write_text(
            '#include "esp8266.h"\n'
            'int esp8266_base(void) { return 1; }\n'
            '#if ESP8266_ENABLE_CUSTOM_AT\n'
            'int esp8266_custom(void) { return 2; }\n#endif\n')
        for index, source in enumerate(SOURCES[1:]):
            (self.root / source).write_text(f'int fixture_{index}(void);\n')
        subprocess.run(["git", "init", "-q", str(self.root)], check=True)
        subprocess.run(["git", "-C", str(self.root), "-c", "user.name=Fixture",
                        "-c", "user.email=fixture@example.invalid", "commit", "-q",
                        "--allow-empty", "-m", "fixture"], check=True)
        script = Path(__file__).with_name("api_audit.py")
        result = subprocess.run([sys.executable, str(script), "--root", str(self.root)],
                                check=True, capture_output=True, text=True)
        report = json.loads(result.stdout)
        self.assertEqual(report["status"], "PASS")
        self.assertEqual(len(report["inventories"]), 13)
        self.assertTrue(all(row["consumer_link"] == "PASS"
                            for row in report["inventories"].values()))
        self.assertNotIn("esp8266_custom", report["inventories"]["minimal"]["definitions"])
        self.assertIn("esp8266_custom", report["inventories"]["full"]["definitions"])

    def test_cross_translation_unit_type_conflict(self) -> None:
        # No header included in this implementation: nm alone cannot tell the
        # difference between int(void) and long(void).
        (self.root / "src/demo.c").write_text(
            "long esp8266_always(void) { return 1; }\n"
            "int esp8266_nested(void) { return 1; }\n"
            "int esp8266_optional(int value) { return value; }\n")
        with self.assertRaises(subprocess.CalledProcessError):
            self.measure(True)

    def test_unresolved_internal_reference(self) -> None:
        (self.root / "src/demo.c").write_text(SOURCE +
            "extern int missing_dependency(void);\n"
            "int esp8266_needs_dependency(void) { return missing_dependency(); }\n")
        with self.assertRaises(subprocess.CalledProcessError):
            self.measure(True)

    def test_link_probe(self) -> None:
        result = self.measure(True)
        self.assertEqual(result["forced_header_check"], "PASS")
        self.assertEqual(result["consumer_link"], "PASS")

    def test_conflicting_definition(self) -> None:
        (self.root / "src/demo.c").write_text(SOURCE.replace(
            "int esp8266_always(void) {", "long esp8266_always(void) {"))
        with self.assertRaises(subprocess.CalledProcessError):
            self.measure(True)


if __name__ == "__main__":
    unittest.main()
