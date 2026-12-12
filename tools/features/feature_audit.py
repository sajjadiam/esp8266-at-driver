"""Measure feature macros and the compiled capability mask via native C11."""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path
from typing import Any

FEATURES = {
    "WIFI": "WIFI", "TCP": "TCP", "UDP": "UDP", "TLS": "TLS",
    "PASSIVE_RX": "PASSIVE_RX", "CUSTOM_AT": "CUSTOM_AT",
    "STATISTICS": "STATISTICS", "BOOT_MANAGEMENT": "BOOT",
    "LOGGING": "LOGGING", "EVENT_QUEUE": "EVENT_QUEUE",
    "AUTO_RECOVERY": "AUTO_RECOVERY", "IPV6": "IPV6", "DNS": "DNS",
    "PING": "PING", "SNTP": "SNTP", "WIFI_STA": "WIFI_STA",
    "WIFI_AP": "WIFI_AP", "WIFI_SCAN": "WIFI_SCAN",
    "TCP_SERVER": "TCP_SERVER", "RX_LINEAR_BUFFER": "RX_LINEAR",
    "RX_RING_BUFFER": "RX_RING", "RX_CALLBACK": "RX_CALLBACK",
    "TX_COPY": "TX_COPY", "TX_STREAM": "TX_STREAM",
    "UART_RECONFIGURATION": "UART_RECONFIGURATION",
    "PERSISTENT_CONFIG": "PERSISTENT_CONFIG", "SLEEP": "SLEEP",
}
RESERVED: frozenset[str] = frozenset()
BUILD_ONLY = frozenset({"TCP_CLIENT", "SOFTWARE_RESET", "POWER_CYCLE", "SERVER_SHARED_RX",
                        "COMPACT_PROFILE_RULES", "WIFI_AP_DHCP_DIAGNOSTICS",
                        "DEFAULT_COMMAND_TABLE", "PROFILE_ESP_AT_2_3",
                        "PROFILE_ESP_AT_2_2", "PROFILE_NONOS_AT", "CUSTOM_PROFILE"})
MINIMAL = ("WIFI", "TCP", "CUSTOM_AT", "DEFAULT_COMMAND_TABLE", "PROFILE_ESP_AT_2_3")
FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Wconversion",
         "-Wsign-conversion", "-Wundef", "-Werror", "-Isrc")


def run(root: Path, *args: str) -> str:
    return subprocess.run(args, cwd=root, check=True, stdout=subprocess.PIPE,
                          text=True, encoding="utf-8",
                          env={**os.environ, "LC_ALL": "C"}).stdout


def switches(root: Path) -> set[str]:
    text = (root / "src/esp8266_config.h").read_text(encoding="utf-8")
    names = set(re.findall(r"^#ifndef ESP8266_ENABLE_([A-Z0-9_]+)\s*$", text,
                           re.MULTILINE))
    expected = set(FEATURES) | BUILD_ONLY
    if names != expected:
        raise ValueError(f"review macro inventory: added={sorted(names - expected)}, "
                         f"missing={sorted(expected - names)}")
    return names


def modes(names: set[str]) -> dict[str, list[str]]:
    return {
        "default": [],
        "software_reset_off": ["-DESP8266_ENABLE_SOFTWARE_RESET=0"],
        "power_cycle_off": ["-DESP8266_ENABLE_POWER_CYCLE=0"],
        "compact_profile": ["-DESP8266_ENABLE_COMPACT_PROFILE_RULES=1"],
        "ap_diagnostics_off": ["-DESP8266_ENABLE_WIFI_AP=1",
                               "-DESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=0"],
        "ap_diagnostics_on": ["-DESP8266_ENABLE_WIFI_AP=1",
                              "-DESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=1"],
        "server_shared_rx": ["-DESP8266_ENABLE_TCP_SERVER=1", "-DESP8266_ENABLE_TCP_CLIENT=0",
                             "-DESP8266_ENABLE_SERVER_SHARED_RX=1", "-DESP8266_ENABLE_CUSTOM_AT=0",
                             "-DESP8266_ENABLE_PASSIVE_RX=0"],
        "minimal": [f"-DESP8266_ENABLE_{n}=0" for n in MINIMAL],
        "full": [f"-DESP8266_ENABLE_{n}=1" for n in sorted(names)],
        "udp": ["-DESP8266_ENABLE_TCP=0", "-DESP8266_ENABLE_UDP=1"],
        "tls": ["-DESP8266_ENABLE_TCP=0", "-DESP8266_ENABLE_TLS=1"],
        "no_table": ["-DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0"],
        "typed_network": ["-DESP8266_ENABLE_CUSTOM_AT=0"],
        "server_enabled": ["-DESP8266_ENABLE_TCP=1", "-DESP8266_ENABLE_TCP_SERVER=1"],
        "server_only": ["-DESP8266_ENABLE_TCP=1", "-DESP8266_ENABLE_TCP_SERVER=1",
                        "-DESP8266_ENABLE_TCP_CLIENT=0"],
    }


def probe_source(names: set[str]) -> str:
    lines = ['#include "esp8266.h"', '#include <inttypes.h>', '#include <stdio.h>',
             'int main(void)', '{']
    for name in sorted(names | {"NETWORK"}):
        lines.append(f'    printf("macro {name} %" PRIuMAX "\\n", '
                     f'(uintmax_t)(ESP8266_ENABLE_{name}));')
    for name, bit in sorted(FEATURES.items()):
        lines.append(f'    printf("bit {name} %" PRIuMAX "\\n", '
                     f'(uintmax_t)(ESP8266_FEATURE_{bit}));')
    lines += ['    printf("mask SW_COMPILED %" PRIuMAX "\\n", '
              '(uintmax_t)(ESP8266_SW_COMPILED));', '    return 0;', '}']
    return '\n'.join(lines) + '\n'


def parse(output: str, names: set[str]) -> dict[str, Any]:
    rows: dict[str, dict[str, int]] = {"macro": {}, "bit": {}, "mask": {}}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) != 3:
            raise ValueError("bad probe record")
        kind, name, value = fields
        if kind not in rows or name in rows[kind] or not re.fullmatch(r"[0-9]+", value):
            raise ValueError("invalid or duplicate probe record")
        rows[kind][name] = int(value)
    macros, bits, masks = rows["macro"], rows["bit"], rows["mask"]
    if (set(macros) != names | {"NETWORK"} or set(bits) != set(FEATURES)
            or set(masks) != {"SW_COMPILED"}):
        raise ValueError("incomplete or unexpected probe records")
    if any(v not in (0, 1) for v in macros.values()):
        raise ValueError("nonboolean feature switch")
    if (any(v <= 0 or v > 0x80000000 or v & (v - 1) for v in bits.values())
            or len(set(bits.values())) != len(bits)):
        raise ValueError("invalid or duplicate feature bits")
    mask = masks["SW_COMPILED"]
    if not 0 <= mask <= 0xFFFFFFFF:
        raise ValueError("invalid capability mask")
    expected = 0
    for name, bit in bits.items():
        if macros[name] and name not in RESERVED:
            expected |= bit
    findings = []
    if mask != expected:
        findings.append({"kind": "mask_mismatch", "unexpected_bits": mask & ~expected,
                         "missing_bits": expected & ~mask})
    if any(mask & bits[name] for name in RESERVED):
        findings.append({"kind": "reserved_feature_export"})
    return {"macros": macros, "feature_bits": bits, "compiled_mask": mask,
            "expected_mask": expected, "findings": findings}


def audit(root: Path, cc: str) -> dict[str, Any]:
    names = switches(root)
    results = {}
    with tempfile.TemporaryDirectory(prefix="esp8266-feature-") as temp:
        source = Path(temp) / "probe.c"
        executable = Path(temp) / "probe"
        source.write_text(probe_source(names), encoding="utf-8")
        for name, defs in modes(names).items():
            run(root, cc, *FLAGS, *defs, str(source), "-o", str(executable))
            results[name] = {"defines": defs, **parse(run(root, str(executable)), names)}
    reference = results["default"]["feature_bits"]
    for row in results.values():
        if row["feature_bits"] != reference:
            row["findings"].append({"kind": "feature_bit_drift"})
    return {"compiler": run(root, cc, "--version").splitlines()[0],
            "target": run(root, cc, "-dumpmachine").strip(),
            "reserved": sorted(RESERVED), "build_only": sorted(BUILD_ONLY),
            "configurations": results,
            "status": "FAIL" if any(r["findings"] for r in results.values()) else "PASS"}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--cc", default="gcc")
    args = parser.parse_args()
    root = args.root.resolve()
    try:
        report = audit(root, args.cc)
        report["revision"] = run(root, "git", "rev-parse", "HEAD").strip()
        report["dirty"] = bool(run(root, "git", "status", "--porcelain"))
        print(json.dumps(report, indent=2, sort_keys=True))
        return 0 if report["status"] == "PASS" else 1
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(json.dumps({"status": "ERROR", "error": str(error)}))
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
