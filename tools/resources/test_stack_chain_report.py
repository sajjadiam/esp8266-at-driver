"""Synthetic checks for the direct-call stack inventory."""
import unittest

from stack_chain_report import analyze, assembly_calls


class StackChainTest(unittest.TestCase):
    def test_assembly(self) -> None:
        calls = assembly_calls("""
    .type root,%function
root:
    bl child @ direct call
    b.n tail
    bne .LBB0_1
    blx r3
    bx lr
    .size root, .Lfunc_end0-root
    .type child,%function
child:
    bx lr
    .size child, .Lfunc_end1-child
""")
        self.assertEqual(calls, {"root": ({"child", "tail"}, True),
                                 "child": (set(), False)})

    def test_longest_path(self) -> None:
        frames = {"root": 8, "left": 20, "right": 12, "leaf": 16}
        calls = {"root": ({"left", "right"}, False),
                 "left": ({"runtime"}, True),
                 "right": ({"leaf"}, False), "leaf": (set(), False)}
        self.assertEqual(analyze(frames, calls, ["root"])["root"], {
            "direct_core_bytes": 36, "path": ["root", "right", "leaf"],
            "external_calls": ["runtime"], "indirect_call_functions": ["left"],
        })

    def test_fail_closed(self) -> None:
        with self.assertRaises(ValueError):
            analyze({"a": 4}, {"a": ({"a"}, False)}, ["a"])
        with self.assertRaises(ValueError):
            analyze({"a": 4}, {}, ["a"])
        with self.assertRaises(ValueError):
            analyze({"a": 4}, {"a": (set(), False)}, ["b"])
        with self.assertRaises(ValueError):
            assembly_calls(".type a,%function\na:\n")


if __name__ == "__main__":
    unittest.main()
