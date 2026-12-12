"""Direct core call-chain inventory from optimized Clang Cortex-M0+ assembly.

Not a firmware stack bound: callbacks, runtime helpers, interrupts and LTO
are outside this analysis. All branches between functions are charged as
ordinary calls, including tail calls. Infeasible paths are not pruned.
"""
from __future__ import annotations

import argparse
import json
import re
import tempfile
from functools import lru_cache
from pathlib import Path
from typing import Any

from resource_report import CORE, FLAGS, parse_stack, run
from target_report import CPU, configurations

TYPE = re.compile(r"^\s*\.type\s+([\w.$]+)\s*,\s*%function\s*$")
BRANCH = re.compile(r"^\s*(blx?|bx|b(?:eq|ne|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|hs|lo)?)(?:\.[nw])?\s+([\w.$]+)\s*$")
REGISTER = re.compile(r"r(?:[0-9]|1[0-5])|ip|sp|lr|pc")


def assembly_calls(source: str) -> dict[str, tuple[set[str], bool]]:
    calls: dict[str, tuple[set[str], bool]] = {}
    current = None
    for raw in source.splitlines():
        line = raw.split("@", 1)[0].rstrip()
        match = TYPE.fullmatch(line)
        if match:
            if current is not None or match[1] in calls:
                raise ValueError("unexpected function declaration")
            current = match[1]
            calls[current] = (set(), False)
        if current is None:
            continue
        if re.match(r"^\s*\.size\s+" + re.escape(current) + r"\s*,", line):
            current = None
            continue
        match = BRANCH.fullmatch(line)
        if not match:
            continue
        op, target = match.groups()
        direct, indirect = calls[current]
        if op == "bx" and target == "lr":
            continue
        if op in {"bx", "blx"} and REGISTER.fullmatch(target):
            calls[current] = (direct, True)
        elif not target.startswith(".L"):
            direct.add(target)
    if current is not None or not calls:
        raise ValueError("incomplete function inventory")
    return calls


def analyze(frames: dict[str, int], calls: dict[str, tuple[set[str], bool]],
            roots: list[str]) -> dict[str, Any]:
    if set(frames) != set(calls):
        raise ValueError("frame and function inventories differ")

    if not set(roots) <= frames.keys():
        raise ValueError("missing root frame")
    active: set[str] = set()

    @lru_cache(maxsize=None)
    def visit(name: str) -> tuple[int, tuple[str, ...], frozenset[str], frozenset[str]]:
        if name in active:
            raise ValueError("recursive direct call: " + name)
        active.add(name)
        direct, indirect = calls[name]
        external = set(direct - frames.keys())
        callbacks = {name} if indirect else set()
        longest = (0, ())
        for child in sorted(direct & frames.keys()):
            size, path, missing, sites = visit(child)
            external.update(missing)
            callbacks.update(sites)
            longest = max(longest, (size, path))
        active.remove(name)
        return frames[name] + longest[0], (name, *longest[1]), frozenset(external), frozenset(callbacks)

    result = {}
    for root in roots:
        size, path, external, callbacks = visit(root)
        result[root] = {"direct_core_bytes": size, "path": list(path),
                        "external_calls": sorted(external),
                        "indirect_call_functions": sorted(callbacks)}
    return result


def measure(work: Path, preset: str) -> dict[str, Any]:
    defs, apis, _ = configurations()[preset]
    flags = ["--target=arm-none-eabi", *CPU, *FLAGS, *defs]
    frames: dict[str, int] = {}
    calls: dict[str, tuple[set[str], bool]] = {}
    for source in CORE:
        asm = work / (Path(source).stem + ".s")
        run("clang", *flags, "-S", source, "-o", str(asm))
        unit = assembly_calls(asm.read_text(encoding="utf-8"))
        if calls.keys() & unit.keys():
            raise ValueError("ambiguous function names across units")
        calls.update(unit)
        for row in parse_stack(asm.with_suffix(".su").read_text(encoding="utf-8")):
            name = row["function"].rsplit(":", 1)[-1]
            if name in frames or row["kind"] != "static":
                raise ValueError("duplicate or nonstatic frame: " + name)
            frames[name] = row["bytes"]
    roots = ["esp8266_" + name for name in apis]
    return {"preset": preset, "flags": flags, "frames": frames,
            "calls": {name: {"direct": sorted(direct), "indirect": indirect}
                      for name, (direct, indirect) in calls.items()},
            "roots": analyze(frames, calls, roots)}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preset", default="softap_server_low_memory",
                        choices=("softap_server_low_memory",
                                 "softap_server_low_memory_no_dhcp_diagnostics",
                                 "softap_server", "full_switches"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temporary:
        report = measure(Path(temporary), args.preset)
    print(json.dumps({"compiler": run("clang", "--version").splitlines()[0],
                      "scope": __doc__, **report}, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
