"""Strict parsing regression tests for GNU compiler evidence."""
import unittest

from resource_report import parse_size, parse_stack, server_delta


class ResourceReportTest(unittest.TestCase):
    def test_size(self) -> None:
        self.assertEqual(
            parse_size("text data bss dec hex filename\n100 8 4 112 70 x.o\n"),
            {"text": 100, "data": 8, "bss": 4},
        )
        for bad in ("", "text data bss\n1 2 3 4 0 x.o",
                    "text data bss\n-1 0 0 -1 0 x.o"):
            with self.assertRaises(ValueError):
                parse_size(bad)

    def test_stack(self) -> None:
        rows = parse_stack("src/a.c:1:2:f\t32\tstatic\n"
                           "src/a.c:2:2:g\t64\tdynamic,bounded\n"
                           "src/a.c:3:2:h\t16\tdynamic\n")
        self.assertEqual([row["bytes"] for row in rows], [32, 64, 16])
        self.assertEqual(rows[2]["kind"], "dynamic")
        for bad in ("f\t-1\tstatic", "f\t2\tunknown", "invalid"):
            with self.assertRaises(ValueError):
                parse_stack(bad)


    def test_server_delta(self) -> None:
        off = {
            "instance_sizes": {"handle": 100, "port": 20},
            "core_totals": {"text": 1000, "data": 8, "bss": 0},
            "port_totals": {"text": 100, "data": 0, "bss": 0},
            "stack_frames": [{"source": "src/esp8266.c", "bytes": 40},
                             {"source": "ports/example.c", "bytes": 200}],
        }
        on = {
            "instance_sizes": {"handle": 220, "port": 20, "server_state": 80},
            "core_totals": {"text": 1500, "data": 4, "bss": 0},
            "port_totals": off["port_totals"],
            "stack_frames": [{"source": "src/esp8266.c", "bytes": 64}],
        }
        result = server_delta({"server_off": off, "server_on": on})
        self.assertEqual(result["instance_delta_bytes"], {"handle": 120, "port": 0})
        self.assertEqual(result["core_object_delta_bytes"],
                         {"text": 500, "data": -4, "bss": 0})
        self.assertEqual(result["port_object_delta_bytes"],
                         {"text": 0, "data": 0, "bss": 0})
        self.assertEqual(result["core_max_single_frame_bytes"], {"off": 40, "on": 64})
        self.assertEqual(result["server_only_instance_sizes"], {"server_state": 80})


if __name__ == "__main__":
    unittest.main()
