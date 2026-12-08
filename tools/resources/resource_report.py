"""Reproducible native GCC object, instance and stack-frame inventory."""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
CORE = tuple("src/" + n + ".c" for n in (
    "esp8266", "esp8266_parser", "esp8266_io", "esp8266_response",
    "esp8266_transaction",
))
PORTS = tuple("ports/esp8266_" + n + "_port.c" for n in (
    "buffered", "irq", "dma", "recovery",
))
MINIMAL = (
    "WIFI", "TCP", "CUSTOM_AT", "DEFAULT_COMMAND_TABLE", "PROFILE_ESP_AT_2_3",
)
FLAGS = (
    "-std=c11", "-Os", "-ffreestanding", "-ffunction-sections",
    "-fdata-sections", "-fstack-usage", "-Wall", "-Wextra", "-Wpedantic",
    "-Wconversion", "-Wsign-conversion", "-Wundef", "-Werror",
    "-Isrc", "-Iports",
)


def run(*args: str) -> str:
    return subprocess.run(
        args, cwd=ROOT, check=True, stdout=subprocess.PIPE, text=True,
        encoding="utf-8", env={**os.environ, "LC_ALL": "C"},
    ).stdout


def parse_size(output: str) -> dict[str, int]:
    rows = output.splitlines()
    if len(rows) != 2 or rows[0].split()[:3] != ["text", "data", "bss"]:
        raise ValueError("unexpected GNU size output")
    fields = rows[1].split()
    if len(fields) < 6:
        raise ValueError("incomplete GNU size output")
    values = list(map(int, fields[:4]))
    if min(values) < 0 or sum(values[:3]) != values[3]:
        raise ValueError("inconsistent GNU size totals")
    return dict(zip(("text", "data", "bss"), values[:3]))


def parse_stack(output: str) -> list[dict[str, Any]]:
    result = []
    for line in output.splitlines():
        if not line.strip():
            continue
        location, size, qualifier = line.rsplit("\t", 2)
        amount = int(size)
        if amount < 0 or qualifier not in {"static", "dynamic", "dynamic,bounded"}:
            raise ValueError("invalid GCC stack usage row")
        result.append({"function": location, "bytes": amount, "kind": qualifier})
    return result


def configurations() -> dict[str, list[str]]:
    config = (ROOT / "src/esp8266_config.h").read_text(encoding="utf-8")
    macros = sorted(set(re.findall(
        r"^#ifndef (ESP8266_ENABLE_[A-Z0-9_]+)$", config, re.MULTILINE,
    )))
    if not macros:
        raise ValueError("no feature macros discovered")
    return {
        "minimal": ["-DESP8266_ENABLE_" + n + "=0" for n in MINIMAL],
        "default": [],
        "full": ["-D" + n + "=1" for n in macros],
        "server_off": ["-DESP8266_ENABLE_TCP_SERVER=0"],
        "server_on": ["-DESP8266_ENABLE_TCP_SERVER=1"],
    }


def measure(cc: str, size_tool: str, defs: list[str], work: Path) -> dict[str, Any]:
    objects = {}
    frames = []
    for source in (*CORE, *PORTS):
        obj = work / (Path(source).stem + ".o")
        run(cc, *FLAGS, *defs, "-c", source, "-o", str(obj))
        objects[source] = parse_size(run(size_tool, "-B", str(obj)))
        rows = parse_stack(obj.with_suffix(".su").read_text(encoding="utf-8"))
        frames.extend({"source": source, **row} for row in rows)
    # This executable is only a layout probe; never included in object totals.
    executable = work / "layout"
    run(cc, "-std=c11", "-Isrc", "-Iports", *defs,
        "tools/resources/layout.c", "-o", str(executable))
    layout = json.loads(run(str(executable)))
    if not layout or any(type(v) is not int or v <= 0 for v in layout.values()):
        raise ValueError("invalid native layout report")
    if not frames:
        raise ValueError("no GCC stack usage records")
    unbounded = [row for row in frames if row["kind"] == "dynamic"]
    if unbounded:
        raise ValueError("unbounded dynamic stack: " + json.dumps(unbounded))
    return {
        "defines": defs,
        "instance_sizes": layout,
        "objects": objects,
        "core_totals": {k: sum(objects[s][k] for s in CORE)
                        for k in ("text", "data", "bss")},
        "port_totals": {k: sum(objects[s][k] for s in PORTS)
                        for k in ("text", "data", "bss")},
        "stack_frames": sorted(frames, key=lambda row: (-row["bytes"],
                                                       row["function"])),
    }


def server_delta(configs: dict[str, Any]) -> dict[str, Any]:
    off, on = configs["server_off"], configs["server_on"]

    def delta(key: str) -> dict[str, int]:
        before, after = off[key], on[key]
        return {name: after[name] - before[name]
                for name in sorted(before.keys() & after.keys())}

    def peak(row: dict[str, Any]) -> int:
        return max(frame["bytes"] for frame in row["stack_frames"]
                   if frame["source"] in CORE)

    return {
        "instance_delta_bytes": delta("instance_sizes"),
        "core_object_delta_bytes": delta("core_totals"),
        "port_object_delta_bytes": delta("port_totals"),
        "core_max_single_frame_bytes": {
            "off": peak(off), "on": peak(on),
        },
        "server_only_instance_sizes": {
            name: value for name, value in on["instance_sizes"].items()
            if name not in off["instance_sizes"]
        },
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="gcc")
    parser.add_argument("--size", default="size")
    args = parser.parse_args()
    report: dict[str, Any] = {
        "compiler": run(args.cc, "--version").splitlines()[0],
        "target": run(args.cc, "-dumpmachine").strip(),
        "size_tool": run(args.size, "--version").splitlines()[0],
        "flags": FLAGS,
        "revision": run("git", "rev-parse", "HEAD").strip(),
        "dirty": bool(run("git", "status", "--porcelain")),
        "configurations": {},
    }
    with tempfile.TemporaryDirectory(prefix="esp8266-resource-") as directory:
        for name, defs in configurations().items():
            work = Path(directory) / name
            work.mkdir()
            report["configurations"][name] = measure(
                args.cc, args.size, defs, work,
            )
    report["server_delta"] = server_delta(report["configurations"])
    print(json.dumps(report, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
