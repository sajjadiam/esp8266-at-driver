"""Strict parsing regression tests for GNU compiler evidence."""
import unittest

from resource_report import parse_size, parse_stack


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


if __name__ == "__main__":
    unittest.main()
