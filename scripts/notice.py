#!/usr/bin/env python3
"""Writes NOTICE.md for io.gizlet.runtime-psx from sources.lock.json, upstream.lock.json, rgui_fonts.lock.json, and runtime docs.

Usage: notice.py SOURCES_LOCK UPSTREAM_LOCK RGUI_FONTS_LOCK DOC_DIR VERSION OUTPUT_MD
"""

import json
from pathlib import Path
import re
import sys


def licenses(doc_dir: Path, package: str) -> str:
    copyright_file = doc_dir / package / "copyright"
    if not copyright_file.is_file():
        return ""
    found = []
    text = copyright_file.read_text(encoding="utf-8", errors="replace")
    for match in re.finditer(r"^License:\s*(\S.*)$", text, re.M):
        name = match.group(1).strip()
        if name not in found:
            found.append(name)
    return ", ".join(found[:6])


def main() -> None:
    if len(sys.argv) != 7:
        sys.exit(f"usage: {sys.argv[0]} SOURCES_LOCK UPSTREAM_LOCK RGUI_FONTS_LOCK DOC_DIR VERSION OUTPUT_MD")

    sources_lock_path, upstream_lock_path, rgui_fonts_path, doc_dir, version, output = (
        Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]),
        Path(sys.argv[4]), sys.argv[5], Path(sys.argv[6]),
    )
    lock = json.loads(sources_lock_path.read_text(encoding="utf-8"))
    upstream_lock = json.loads(upstream_lock_path.read_text(encoding="utf-8"))
    rgui_fonts = json.loads(rgui_fonts_path.read_text(encoding="utf-8"))
    snapshot = lock["snapshot"]
    sources = lock["sources"]
    upstreams = upstream_lock["upstream"]
    release = f"https://github.com/gizlet/runtime-psx/releases/tag/v{version}"

    installed = sorted(p.name for p in doc_dir.iterdir() if p.is_dir()) if doc_dir.is_dir() else []
    lines = [
        f"# PlayStation Runtime {version} for Gizlet OS: notices",
        "",
        "This Schema 3 `kind = \"runtime\"` package contains RetroArch 1.22.2 (built from Debian",
        "`forky` source `retroarch`), the open-source `libretro/pcsx_rearmed` PlayStation core",
        "(compiled with ARM64 Ari64 Dynarec, ARM64 NEON GPU, and CHD/PBP/CUE/M3U support), and",
        f"non-Runtime-1 Debian packages from https://snapshot.debian.org/archive/debian/{snapshot}/.",
        "It reuses Gizlet OS Runtime 1 (`libc6`, Mesa, ALSA, PipeWire, `libudev1`, `zlib1g`,",
        "`libzstd1`, `libflac14`, `libfreetype6`, `libpng16-16t64`) and contains no copyrighted",
        "games, PlayStation BIOS/firmware files, or game artwork.",
        "",
        "RetroArch is free software under the GNU General Public License, version 3 or later.",
        "PCSX ReARMed is free software under the GNU General Public License, version 2 or later",
        "(with vendored `libchdr` under BSD-3-Clause, `lzma` under Public Domain, `zstd` under",
        "BSD-3-Clause, and `libretro-common` under MIT). The full copyright and license text of",
        "every included package is stored inside `runtime.sqfs` under `/usr/share/doc/<package>/`.",
        "The Gizlet `bin/launch` runner and packaging scripts are licensed under the MIT License.",
        "",
        "## Corresponding source",
        "",
        f"The complete corresponding source is attached to {release} as",
        f"`io.gizlet.runtime-psx-{version}-source.tar`: the pinned upstream `libretro/pcsx_rearmed`",
        "source archive, the pinned `retroarch-assets` RGUI bitmap fonts and notices, every Debian",
        "source package listed below (including `retroarch`, runtime libraries, and `glibc` for",
        "static `bin/launch`), and this repository's packaging scripts, C runner sources, and",
        "Bazel/Debian lockfiles.",
        "",
        "### Upstream source archives",
        "",
        "| Component | Version | Commit | License |",
        "| --- | --- | --- | --- |",
    ]
    for up in upstreams:
        lines.append(f"| {up['name']} | {up['version']} | `{up['commit']}` | {up['license']} |")
    lines.append(
        f"| {rgui_fonts['name']} (rgui/font) | {rgui_fonts['version']} "
        f"| `{rgui_fonts['commit']}` | {rgui_fonts['license']} |"
    )

    lines += [
        "",
        "### Debian `forky` source packages",
        "",
        "| Source package | Version |",
        "| --- | --- |",
    ]
    for src in sources:
        lines.append(f"| {src['name']} | {src['version']} |")

    lines += [
        "",
        "## Installed packages and their licenses",
        "",
        "| Package | Licenses (from its copyright file) |",
        "| --- | --- |",
    ]
    for pkg in installed:
        lines.append(f"| {pkg} | {licenses(doc_dir, pkg) or 'see its copyright file'} |")

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
