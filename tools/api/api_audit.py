"""Audit public C declarations, native ELF symbols, and link compatibility."""
from __future__ import annotations

import argparse
import collections
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path
from typing import Any

HEADERS = (
    "src/esp8266.h",
    "ports/esp8266_buffered_port.h",
    "ports/esp8266_irq_port.h",
    "ports/esp8266_dma_port.h",
    "ports/esp8266_recovery_port.h",
)
SOURCES = tuple(f"src/{name}.c" for name in (
    "esp8266", "esp8266_parser", "esp8266_io", "esp8266_response",
    "esp8266_transaction",
)) + tuple(f"ports/esp8266_{name}_port.c" for name in (
    "buffered", "irq", "dma", "recovery",
))
FLAGS = (
    "-std=c11", "-ffreestanding", "-Wall", "-Wextra", "-Wpedantic",
    "-Wconversion", "-Wsign-conversion", "-Wundef", "-Werror",
    "-Isrc", "-Iports",
)
MINIMAL = (
    "WIFI", "TCP", "CUSTOM_AT", "DEFAULT_COMMAND_TABLE", "PROFILE_ESP_AT_2_3",
)
PREFIX = "esp8266_"


def run(root: Path, *args: str) -> str:
    return subprocess.run(
        args, cwd=root, check=True, stdout=subprocess.PIPE, text=True,
        encoding="utf-8", env={**os.environ, "LC_ALL": "C"},
    ).stdout


def configurations(root: Path) -> dict[str, list[str]]:
    config = (root / "src/esp8266_config.h").read_text(encoding="utf-8")
    macros = sorted(set(re.findall(
        r"^#ifndef (ESP8266_ENABLE_[A-Z0-9_]+)$", config, re.MULTILINE,
    )))
    if not macros:
        raise ValueError("no feature guards discovered")
    return {
        "default": [],
        "software_reset_off": ["-DESP8266_ENABLE_SOFTWARE_RESET=0"],
        "power_cycle_off": ["-DESP8266_ENABLE_POWER_CYCLE=0"],
        "compact_profile": ["-DESP8266_ENABLE_COMPACT_PROFILE_RULES=1"],
        "server_shared_rx": ["-DESP8266_ENABLE_TCP_SERVER=1", "-DESP8266_ENABLE_TCP_CLIENT=0",
                             "-DESP8266_ENABLE_SERVER_SHARED_RX=1", "-DESP8266_ENABLE_CUSTOM_AT=0",
                             "-DESP8266_ENABLE_PASSIVE_RX=0"],
        "minimal": [f"-DESP8266_ENABLE_{name}=0" for name in MINIMAL],
        "full": [f"-D{name}=1" for name in macros],
        "udp": ["-DESP8266_ENABLE_TCP=0", "-DESP8266_ENABLE_UDP=1"],
        "tls": ["-DESP8266_ENABLE_TCP=0", "-DESP8266_ENABLE_TLS=1"],
        "no_table": ["-DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0"],
        "typed_network": ["-DESP8266_ENABLE_CUSTOM_AT=0"],
        "server_only": ["-DESP8266_ENABLE_TCP_CLIENT=0", "-DESP8266_ENABLE_TCP_SERVER=1",
                        "-DESP8266_ENABLE_CUSTOM_AT=0"],
        "udp_without_tcp_client": ["-DESP8266_ENABLE_TCP_CLIENT=0", "-DESP8266_ENABLE_UDP=1"],
    }


def declarations(root: Path, cc: str, header: str,
                 defs: list[str]) -> dict[str, str]:
    """Use Clang AST rather than regex over C declarations.

    Includes transitively visible external functions; static helpers excluded.
    Signatures are reported, not used as a cross-compiler ABI fingerprint.
    """
    ast = json.loads(run(root, cc, *FLAGS, *defs, "-x", "c",
                         "-fsyntax-only", "-Wno-unused-function",
                         "-Xclang", "-ast-dump=json", header))
    if ast.get("kind") != "TranslationUnitDecl":
        raise ValueError(f"unexpected AST root: {header}")
    names: dict[str, str] = {}
    for node in ast.get("inner", []):
        name = node.get("name", "")
        if (node.get("kind") != "FunctionDecl" or not name.startswith(PREFIX)
                or node.get("storageClass") == "static" or node.get("isImplicit")):
            continue
        signature = node.get("type", {}).get("qualType")
        if not isinstance(signature, str) or not signature:
            raise ValueError(f"missing function type: {name}")
        # Clang has already checked redeclarations inside this translation unit.
        names[name] = signature
    return names


def object_functions(root: Path, nm: str, obj: Path) -> set[str]:
    output = run(root, nm, "--format=posix", "--extern-only", "--defined-only", str(obj))
    names = set()
    for line in output.splitlines():
        fields = line.split()
        if not fields:
            continue
        if len(fields) < 3 or len(fields[1]) != 1:
            raise ValueError(f"unexpected nm record: {line}")
        if fields[0].startswith(PREFIX) and fields[1] in {"T", "W"}:
            names.add(fields[0])
    return names


def inventory(root: Path, cc: str, nm: str, defs: list[str], work: Path,
              headers: tuple[str, ...] = HEADERS,
              sources: tuple[str, ...] = SOURCES) -> dict[str, Any]:
    visible: dict[str, dict[str, str]] = {}
    owners: dict[str, list[str]] = collections.defaultdict(list)
    for header in headers:
        for name, signature in declarations(root, cc, header, defs).items():
            visible.setdefault(name, {})[header] = signature
    # Force all public declarations into every implementation TU, including
    # implementations that accidentally omit their own public header. The
    # independent unmodified compilation below remains the symbol authority.
    umbrella = work / "public_headers.h"
    umbrella.write_text("".join(f'#include "{header}"\n' for header in headers),
                        encoding="utf-8")
    run(root, cc, *FLAGS, *defs, "-I.", "-x", "c", "-fsyntax-only",
        "-Wno-unused-function", str(umbrella))
    objects = []
    for index, source in enumerate(sources):
        obj = work / f"{index}.o"
        run(root, cc, *FLAGS, *defs, "-c", source, "-o", str(obj))
        run(root, cc, *FLAGS, *defs, "-I.", "-include", str(umbrella),
            "-fsyntax-only", source)
        objects.append(str(obj))
        for name in object_functions(root, nm, obj):
            owners[name].append(source)
    # Missing and duplicate symbols have their own actionable findings. Do not
    # turn those into a generic linker error. Otherwise link every object and
    # a consumer that refers to every visible external public function.
    link_status = "NOT_RUN"
    if set(visible) <= set(owners) and all(len(v) == 1 for v in owners.values()):
        probe = work / "consumer.c"
        lines = ['#include "public_headers.h"']
        for index, name in enumerate(sorted(visible)):
            if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
                raise ValueError(f"invalid C identifier: {name}")
            lines.append(f"__typeof__(&{name}) volatile audit_ref_{index} = &{name};")
        lines.append("int main(void) { return 0; }")
        probe.write_text("\n".join(lines) + "\n", encoding="utf-8")
        run(root, cc, *FLAGS, *defs, "-I.", str(probe), *objects,
            "-o", str(work / "consumer"))
        link_status = "PASS"
    return {"defines": defs, "declarations": visible, "definitions": dict(owners),
            "forced_header_check": "PASS", "consumer_link": link_status}


def findings(inventories: dict[str, dict[str, Any]]) -> dict[str, dict[str, Any]]:
    public = set().union(*(set(row["declarations"]) for row in inventories.values()))
    if not public:
        raise ValueError("no public functions discovered in any configuration")
    result = {}
    for mode, row in inventories.items():
        declared = set(row["declarations"])
        defined = set(row["definitions"])
        result[mode] = {
            "missing_definitions": sorted(declared - defined),
            "disabled_exports": sorted((public - declared) & defined),
            "duplicate_definitions": {
                name: owners for name, owners in sorted(row["definitions"].items())
                if len(owners) > 1
            },
            # Internal cross-TU functions may intentionally have external linkage.
            "other_external_functions": sorted(defined - public),
        }
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--cc", default="clang", help="native Clang executable")
    parser.add_argument("--nm", default="nm", help="GNU nm for native ELF")
    args = parser.parse_args()
    root = args.root.resolve()
    try:
        inventories = {}
        with tempfile.TemporaryDirectory(prefix="esp8266-api-") as temp:
            for mode, defs in configurations(root).items():
                work = Path(temp) / mode
                work.mkdir()
                inventories[mode] = inventory(root, args.cc, args.nm, defs, work)
        issues = findings(inventories)
        passed = not any(
            row[key] for row in issues.values()
            for key in ("missing_definitions", "disabled_exports", "duplicate_definitions")
        )
        report = {
            "revision": run(root, "git", "rev-parse", "HEAD").strip(),
            "dirty": bool(run(root, "git", "status", "--porcelain")),
            "compiler": run(root, args.cc, "--version").splitlines()[0],
            "target": run(root, args.cc, "-dumpmachine").strip(),
            "flags": FLAGS, "status": "PASS" if passed else "FAIL",
            "inventories": inventories, "findings": issues,
        }
        print(json.dumps(report, indent=2, sort_keys=True))
        return 0 if passed else 1
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(json.dumps({"status": "ERROR", "error": str(error)}))
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
