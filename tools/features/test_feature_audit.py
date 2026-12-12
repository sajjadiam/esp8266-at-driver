"""Native compiler tests using a synthetic header contract, not the driver."""
from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from feature_audit import BUILD_ONLY, FEATURES, audit, parse, switches

NAMES = set(FEATURES) | BUILD_ONLY


class FeatureAuditTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / "src").mkdir()
        self.config = self.root / "src/esp8266_config.h"
        self.header = self.root / "src/esp8266.h"
        self.config.write_text(''.join(f'#ifndef ESP8266_ENABLE_{name}\n'
                                       f'#define ESP8266_ENABLE_{name} 0\n#endif\n'
                                       for name in sorted(NAMES)) +
                               '#define ESP8266_ENABLE_NETWORK (ESP8266_ENABLE_TCP || '
                               'ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS)\n')
        self.write_header()

    def write_header(self, *, leak: bool = False, omit: str = "", duplicate: bool = False,
                     drift: bool = False) -> None:
        lines = ['#include <stdint.h>', '#include "esp8266_config.h"']
        for i, (name, bit) in enumerate(FEATURES.items()):
            shift = 0 if duplicate and i == 1 else i
            if drift and name == "WIFI":
                lines.append(f'#define ESP8266_FEATURE_{bit} '
                             '(UINT32_C(1) << (ESP8266_ENABLE_TCP ? 31 : 0))')
            else:
                lines.append(f'#define ESP8266_FEATURE_{bit} (UINT32_C(1) << {shift})')
        mask = ' | '.join(f'(ESP8266_ENABLE_{name} ? ESP8266_FEATURE_{bit} : UINT32_C(0))'
                          for name, bit in FEATURES.items()
                          if name != omit)
        if leak:
            mask += " | ESP8266_FEATURE_TCP_SERVER"
        lines.append(f'#define ESP8266_SW_COMPILED ({mask})')
        self.header.write_text('\n'.join(lines) + '\n')

    def test_fifteen_configurations(self) -> None:
        for cc in ("gcc", "clang"):
            with self.subTest(cc=cc):
                report = audit(self.root, cc)
                self.assertEqual(report["status"], "PASS")
                self.assertEqual(len(report["configurations"]), 15)
                row = report["configurations"]["server_enabled"]
                self.assertEqual(row["macros"]["TCP_SERVER"], 1)
                self.assertTrue(row["compiled_mask"] & row["feature_bits"]["TCP_SERVER"])
                self.assertEqual(row["compiled_mask"], row["expected_mask"])
                default = report["configurations"]["default"]
                off = report["configurations"]["software_reset_off"]
                self.assertEqual(off["macros"]["SOFTWARE_RESET"], 0)
                self.assertEqual(off["compiled_mask"], default["compiled_mask"])
                off = report["configurations"]["power_cycle_off"]
                self.assertEqual(off["macros"]["POWER_CYCLE"], 0)
                self.assertEqual(off["compiled_mask"], default["compiled_mask"])
                compact = report["configurations"]["compact_profile"]
                self.assertEqual(compact["macros"]["COMPACT_PROFILE_RULES"], 1)
                self.assertEqual(compact["compiled_mask"], default["compiled_mask"])
                self.assertFalse(default["compiled_mask"] & default["feature_bits"]["TCP_SERVER"])
                on = report["configurations"]["ap_diagnostics_on"]
                off = report["configurations"]["ap_diagnostics_off"]
                self.assertEqual(on["macros"]["WIFI_AP_DHCP_DIAGNOSTICS"], 1)
                self.assertEqual(off["macros"]["WIFI_AP_DHCP_DIAGNOSTICS"], 0)
                self.assertEqual(on["compiled_mask"], off["compiled_mask"])
                self.assertTrue(on["compiled_mask"] & on["feature_bits"]["WIFI_AP"])

    def test_disabled_server_leak(self) -> None:
        self.write_header(leak=True)
        report = audit(self.root, "gcc")
        self.assertEqual(report["status"], "FAIL")
        row = report["configurations"]["default"]
        self.assertIn({"kind": "mask_mismatch", "unexpected_bits": row["feature_bits"]["TCP_SERVER"],
                       "missing_bits": 0}, row["findings"])

    def test_enabled_server_missing(self) -> None:
        self.write_header(omit="TCP_SERVER")
        report = audit(self.root, "gcc")
        self.assertEqual(report["status"], "FAIL")
        row = report["configurations"]["server_enabled"]
        self.assertIn({"kind": "mask_mismatch", "unexpected_bits": 0,
                       "missing_bits": row["feature_bits"]["TCP_SERVER"]}, row["findings"])

    def test_missing_bit(self) -> None:
        self.write_header(omit="WIFI")
        report = audit(self.root, "gcc")
        self.assertEqual(report["status"], "FAIL")
        self.assertTrue(report["configurations"]["full"]["findings"][0]["missing_bits"])

    def test_duplicate_bit(self) -> None:
        self.write_header(duplicate=True)
        with self.assertRaises(ValueError):
            audit(self.root, "gcc")

    def test_feature_bit_drift(self) -> None:
        self.write_header(drift=True)
        report = audit(self.root, "gcc")
        self.assertEqual(report["status"], "FAIL")
        self.assertIn({"kind": "feature_bit_drift"},
                      report["configurations"]["full"]["findings"])

    def test_unreviewed_macro(self) -> None:
        with self.config.open("a") as stream:
            stream.write('#ifndef ESP8266_ENABLE_NEW\n#define ESP8266_ENABLE_NEW 0\n#endif\n')
        with self.assertRaises(ValueError):
            switches(self.root)

    def test_malformed_probe(self) -> None:
        for value in ("", "macro TCP 0\nmacro TCP 0\n", "bad TCP 1\n", "macro TCP -1\n"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                parse(value, NAMES)


if __name__ == "__main__":
    unittest.main()
