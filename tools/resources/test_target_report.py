"""Regression tests for target footprint evidence accounting."""
import unittest

from target_report import account, configurations, parse_sections, symbol_sizes


class TargetReportTest(unittest.TestCase):
    def test_sections(self) -> None:
        rows = parse_sections(
            "  0 .text 00000020 08000000 08000000 00000100 2**2\n"
            "                  CONTENTS, ALLOC, LOAD, READONLY, CODE\n"
            "  1 .rodata 00000008 08000020 08000020 00000120 2**2\n"
            "                  CONTENTS, ALLOC, LOAD, READONLY, DATA\n"
            "  2 .data 00000004 20000000 08000028 00000200 2**2\n"
            "                  CONTENTS, ALLOC, LOAD, DATA\n"
            "  3 .bss 00000010 20000004 20000004 00000204 2**2\n"
            "                  ALLOC\n"
            "  4 .comment 00000018 00000000 00000000 00000300 2**0\n"
            "                  CONTENTS, READONLY\n"
        )
        self.assertEqual(account(rows), {
            "flash": 44, "code": 32, "ro": 8, "rw": 4, "zi": 16,
            "static_ram": 20, "flash_span": 44, "ram_span": 20,
        })
        rows[0]["lma"] = 0
        with self.assertRaises(ValueError):
            account(rows)
        with self.assertRaises(ValueError):
            parse_sections("")

    def test_symbols(self) -> None:
        self.assertEqual(symbol_sizes("08000000 00000020 T test\n"), {
            "test": {"address": 0x08000000, "bytes": 32, "kind": "T"},
        })

    def test_low_memory_presets(self) -> None:
        configs = configurations()
        dense, roots, network = configs["softap_server_dense_rules"]
        control, control_roots, control_network = configs["softap_server_low_memory_control"]
        lean, lean_roots, lean_network = configs["softap_server_low_memory"]
        self.assertTrue(network and control_network and lean_network)
        self.assertEqual(control_roots, roots)
        self.assertEqual(lean_roots, roots)
        self.assertEqual(set(control) - set(dense), {
            "-DESP8266_ENABLE_SOFTWARE_RESET=0", "-DESP8266_ENABLE_POWER_CYCLE=0",
            "-DESP8266_ENABLE_SERVER_SHARED_RX=1", "-DESP8266_ENABLE_COMPACT_PROFILE_RULES=1",
        })
        self.assertEqual(set(dense) - set(control), {
            "-DESP8266_ENABLE_SOFTWARE_RESET=1", "-DESP8266_ENABLE_POWER_CYCLE=1",
            "-DESP8266_ENABLE_SERVER_SHARED_RX=0", "-DESP8266_ENABLE_COMPACT_PROFILE_RULES=0",
        })
        self.assertEqual(set(lean) - set(control), {"-DBENCH_PAYLOAD_SLOTS=1"})
        self.assertFalse(set(control) - set(lean))

    def test_presets(self) -> None:
        configs = configurations()
        defs, roots, network = configs["softap_server"]
        self.assertTrue(network)
        self.assertIn("-DESP8266_ENABLE_TCP_SERVER=1", defs)
        self.assertIn("-DESP8266_ENABLE_TCP_CLIENT=0", defs)
        dense, dense_roots, _ = configs["softap_server_dense_rules"]
        compact, compact_roots, _ = configs["softap_server_compact_rules"]
        self.assertEqual(dense_roots, roots)
        self.assertEqual(compact_roots, roots)
        self.assertEqual(set(dense) - set(defs), {"-DBENCH_PROFILE_RULES=1"})
        self.assertEqual(set(compact) - set(dense), {"-DESP8266_ENABLE_COMPACT_PROFILE_RULES=1"})
        self.assertEqual(set(dense) - set(compact), {"-DESP8266_ENABLE_COMPACT_PROFILE_RULES=0"})
        control, control_roots, _ = configs["softap_server_shared_rx_control"]
        shared, shared_roots, _ = configs["softap_server_shared_rx"]
        self.assertEqual(control_roots, roots)
        self.assertEqual(shared_roots, roots)
        self.assertEqual(set(control) - set(defs), {"-DESP8266_ENABLE_SERVER_SHARED_RX=1"})
        self.assertEqual(set(shared) - set(control), {"-DBENCH_PAYLOAD_SLOTS=1"})
        self.assertFalse(set(control) - set(shared))
        off, off_roots, _ = configs["softap_server_no_software_reset"]
        self.assertEqual(off_roots, roots)
        self.assertEqual(set(off) - set(defs), {"-DESP8266_ENABLE_SOFTWARE_RESET=0"})
        self.assertEqual(set(defs) - set(off), {"-DESP8266_ENABLE_SOFTWARE_RESET=1"})
        power_off, power_roots, _ = configs["softap_server_no_power_cycle"]
        self.assertEqual(power_roots, roots)
        self.assertEqual(set(power_off) - set(defs), {"-DESP8266_ENABLE_POWER_CYCLE=0"})
        both, both_roots, _ = configs["softap_server_no_reset_or_power_cycle"]
        self.assertEqual(both_roots, roots)
        self.assertEqual(set(both) - set(off), {"-DESP8266_ENABLE_POWER_CYCLE=0"})
        control, control_roots, _ = configs["softap_server_client_on"]
        self.assertEqual(control_roots, roots)
        self.assertEqual(set(control) - set(defs), {"-DESP8266_ENABLE_TCP_CLIENT=1"})
        self.assertIn("-DESP8266_ENABLE_PASSIVE_RX=0", defs)
        self.assertIn("-DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0", defs)
        table, table_roots, _ = configs["softap_server_table"]
        self.assertEqual(table_roots, roots)
        self.assertEqual(set(table) - set(defs), {"-DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=1"})
        self.assertIn("server_start", roots)
        self.assertIn("send", roots)
        self.assertNotIn("connect", roots)
        self.assertFalse(configs["minimal_core"][2])


if __name__ == "__main__":
    unittest.main()
