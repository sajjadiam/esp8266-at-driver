"""Native link audit of optional port engines and diagnostic switches.

Uses the low-memory SoftAP API roots, not runnable firmware. Caller-owned
adapter instances, queues, counters, product profile and stack chains excluded.
"""
from __future__ import annotations

import argparse
import json
import re
import tempfile
from pathlib import Path
from typing import Any

from resource_report import CORE, FLAGS, PORTS, ROOT, parse_size, parse_stack, run
from target_report import AP, BASE, FIXTURE, NETWORK, SERVER, STORAGE, STREAM, WIFI

DIAGNOSTICS = ("STATISTICS", "LOGGING", "EVENT_QUEUE")
ENABLED = frozenset(("WIFI", "WIFI_AP", "TCP", "TCP_SERVER", "RX_LINEAR_BUFFER",
                     "PROFILE_ESP_AT_2_3", "SERVER_SHARED_RX", "COMPACT_PROFILE_RULES"))
DIAG_APIS = {"STATISTICS": ("esp8266_get_statistics", "esp8266_reset_statistics"),
             "LOGGING": (), "EVENT_QUEUE": ("esp8266_take_event",)}


def definitions(active: tuple[str, ...]) -> list[str]:
    source = (ROOT / "src/esp8266_config.h").read_text(encoding="utf-8")
    names = set(re.findall(r"^#ifndef ESP8266_ENABLE_([A-Z0-9_]+)$", source, re.M))
    enabled = ENABLED | set(active)
    if not enabled <= names:
        raise ValueError("unknown audit feature")
    return [f"-DESP8266_ENABLE_{n}={int(n in enabled)}" for n in sorted(names)]


def symbols(path: Path) -> set[str]:
    return {line.split()[-1] for line in run("nm", "-g", "--defined-only", str(path)).splitlines()
            if len(line.split()) >= 3}


def measure(cc: str, work: Path, active: tuple[str, ...]) -> dict[str, Any]:
    work.mkdir()
    defs = definitions(active)
    flags = [*FLAGS, "-fno-pie", *defs, "-DBENCH_PAYLOAD_SLOTS=1"]
    fixture = work / "fixture.c"
    fixture.write_text(FIXTURE + "\nint main(void) { return 0; }\n", encoding="utf-8")
    objects = {}
    for source in (*CORE, *PORTS, str(fixture)):
        obj = work / (Path(source).stem + ".o")
        run(cc, *flags, "-c", source, "-o", str(obj))
        objects[source] = obj
    core = [str(objects[s]) for s in (*CORE, str(fixture))]
    ports = [str(objects[s]) for s in PORTS]
    port_symbols = {Path(s).stem: symbols(objects[s]) for s in PORTS}
    all_ports = set().union(*port_symbols.values())
    if not all(port_symbols.values()):
        raise ValueError("empty port positive-control symbol set")
    archive = work / "ports.a"
    run("ar", "rcs", str(archive), *ports)
    roots = ["esp8266_" + n for n in BASE + WIFI + AP + NETWORK + STREAM + SERVER]
    roots += ["bench_" + n for n in STORAGE + ("links", "payload")]
    roots += [n for feature in active for n in DIAG_APIS[feature]]
    expected_diag = {n for feature in active for n in DIAG_APIS[feature]}
    all_diag = set().union(*map(set, DIAG_APIS.values()))

    def link(name: str, extra: list[str], gc: bool,
             added: set[str] | None = None) -> tuple[dict[str, int], set[str]]:
        elf = work / name
        required = set(roots) | (added or set())
        run(cc, "-no-pie", *(["-Wl,--gc-sections"] if gc else []),
            *["-Wl,--undefined=" + n for n in sorted(required)],
            *core, *extra, "-o", str(elf))
        present = symbols(elf)
        if not required <= present or present & all_diag != expected_diag:
            raise ValueError(f"{name}: missing roots or diagnostic API mismatch")
        return parse_size(run("size", "-B", str(elf))), present

    gc_base, present = link("gc_base", [], True)
    gc_direct, direct = link("gc_direct", ports, True)
    gc_archive, archive_gc_present = link("gc_archive", [str(archive)], True)
    plain, plain_present = link("plain_base", [], False)
    archived, archive_present = link("plain_archive", [str(archive)], False)
    if any(s & all_ports for s in (present, direct, archive_gc_present, plain_present, archive_present)):
        raise ValueError("unrequested port symbol retained")
    if gc_base != gc_direct or gc_base != gc_archive or plain != archived:
        raise ValueError("unrequested port objects changed linked section totals")
    plain_direct, plain_direct_present = link("plain_direct", ports, False)
    if not all_ports <= plain_direct_present:
        raise ValueError("plain direct-link control did not retain all port APIs")
    controls = {}
    if not active:
        for name, requested in port_symbols.items():
            size, used = link(name, [str(archive)], True, requested)
            expected = requested | (port_symbols["esp8266_buffered_port"] if name in
                                    ("esp8266_irq_port", "esp8266_dma_port") else set())
            if used & all_ports != expected:
                raise ValueError(f"{name}: unexpected optional port dependency")
            controls[name] = {"size": size, "retained": sorted(used & all_ports)}
    frames = [row for s in CORE for row in
              parse_stack(objects[s].with_suffix(".su").read_text(encoding="utf-8"))]
    if not frames or any(row["kind"] == "dynamic" for row in frames):
        raise ValueError("missing or unbounded stack frame evidence")
    layout = work / "layout"
    run(cc, "-std=c11", "-Isrc", "-Iports", *defs,
        "tools/resources/layout.c", "-o", str(layout))
    return {"defines": defs, "gc_core": gc_base, "gc_direct_ports": gc_direct,
            "gc_archive": gc_archive,
            "plain_core": plain, "plain_archive": archived, "plain_direct_ports": plain_direct,
            "port_controls": controls, "diagnostic_symbols": sorted(expected_diag),
            "layout": json.loads(run(str(layout))),
            "largest_frames": sorted(frames, key=lambda row: row["bytes"], reverse=True)[:5]}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", choices=("gcc", "clang"), required=True)
    args = parser.parse_args()
    modes = {"off": (), **{n.lower(): (n,) for n in DIAGNOSTICS}, "all": DIAGNOSTICS}
    with tempfile.TemporaryDirectory() as temporary:
        report = {name: measure(args.cc, Path(temporary) / name, active)
                  for name, active in modes.items()}
    print(json.dumps({"compiler": run(args.cc, "--version").splitlines()[0],
                      "status": "PASS", "configurations": report}, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
