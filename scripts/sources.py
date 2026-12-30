#!/usr/bin/env python3
"""Collects SHA-256 verified upstream, RGUI font, Debian sources, and packaging files into *-source.tar.

Usage: sources.py SOURCES_LOCK UPSTREAM_LOCK RGUI_FONTS_LOCK VERSION OUTPUT_TAR
"""

from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tarfile
import time
from urllib.request import Request, urlopen

SNAPSHOT_URL = "https://snapshot.debian.org/archive/debian/{snapshot}/{path}"
EXCLUDE_TOP = {".git", ".cache", "dist", "target", "build", "__pycache__"}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def fetch_verified(url: str, checksum: str, dest: Path) -> Path:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.is_file() and sha256_file(dest) == checksum:
        return dest
    tmp = dest.with_suffix(dest.suffix + ".part")
    last_err = None
    for attempt in range(4):
        try:
            req = Request(url, headers={"User-Agent": "gizlet-runtime-psx-sources/1.0"})
            with urlopen(req, timeout=180) as response, tmp.open("wb") as stream:
                shutil.copyfileobj(response, stream)
            if sha256_file(tmp) != checksum:
                tmp.unlink(missing_ok=True)
                raise ValueError(f"Checksum mismatch for {dest.name}")
            tmp.replace(dest)
            return dest
        except Exception as exc:
            tmp.unlink(missing_ok=True)
            last_err = exc
            if attempt < 3:
                time.sleep(2 * (attempt + 1))
    raise RuntimeError(f"Failed fetching {url}: {last_err}")


def should_include_packaging(rel: Path) -> bool:
    parts = rel.parts
    if not parts:
        return False
    if parts[0] in EXCLUDE_TOP or parts[0].startswith("bazel-"):
        return False
    if any(p == "__pycache__" for p in parts):
        return False
    if rel.suffix in (".gzl", ".sqfs"):
        return False
    return True


def main() -> None:
    if len(sys.argv) != 6:
        sys.exit(f"usage: {sys.argv[0]} SOURCES_LOCK UPSTREAM_LOCK RGUI_FONTS_LOCK VERSION OUTPUT_TAR")

    lock_path = Path(sys.argv[1])
    upstream_lock_path = Path(sys.argv[2])
    rgui_fonts_path = Path(sys.argv[3])
    version = sys.argv[4]
    output_tar = Path(sys.argv[5])
    project = Path(__file__).resolve().parent.parent
    cache_dir = project / ".cache" / "sources"
    upstream_cache_dir = project / ".cache" / "upstream"
    assets_cache_dir = project / ".cache" / "rgui-fonts"

    lock = json.loads(lock_path.read_text(encoding="utf-8"))
    upstream_lock = json.loads(upstream_lock_path.read_text(encoding="utf-8"))
    rgui_fonts = json.loads(rgui_fonts_path.read_text(encoding="utf-8"))
    snapshot = lock["snapshot"]
    deb_tasks = []
    upstream_tasks = []
    asset_tasks = []
    sources_list_lines = []

    for up in upstream_lock["upstream"]:
        sources_list_lines.append(f"upstream:{up['name']}={up['version']} ({up['commit']})\n")
        upstream_tasks.append((up["url"], up["sha256"], upstream_cache_dir / up["filename"]))

    asset_prefix = f"assets/{rgui_fonts['name']}-{rgui_fonts['version']}"
    sources_list_lines.append(f"assets:{rgui_fonts['name']}={rgui_fonts['version']} ({rgui_fonts['commit']})\n")
    for item in rgui_fonts["files"]:
        asset_tasks.append((
            rgui_fonts["base_url"] + item["path"],
            item["sha256"],
            assets_cache_dir / item["filename"],
            f"{asset_prefix}/{item['path']}",
        ))

    for src in lock["sources"]:
        sources_list_lines.append(f"{src['name']}={src['version']}\n")
        for f in src["files"]:
            url = SNAPSHOT_URL.format(snapshot=snapshot, path=f["path"])
            deb_tasks.append((url, f["sha256"], cache_dir / f["filename"]))

    with ThreadPoolExecutor(max_workers=4) as pool:
        deb_futures = [pool.submit(fetch_verified, url, sha, dest) for url, sha, dest in deb_tasks]
        up_futures = [pool.submit(fetch_verified, url, sha, dest) for url, sha, dest in upstream_tasks]
        asset_futures = [
            (arcname, pool.submit(fetch_verified, url, sha, dest))
            for url, sha, dest, arcname in asset_tasks
        ]
        downloaded_debs = sorted(t.result() for t in deb_futures)
        downloaded_upstreams = sorted(t.result() for t in up_futures)
        downloaded_assets = sorted((arcname, t.result()) for arcname, t in asset_futures)

    sources_list_path = cache_dir / "sources.list"
    sources_list_path.parent.mkdir(parents=True, exist_ok=True)
    sources_list_path.write_text("".join(sorted(sources_list_lines)), encoding="utf-8")

    output_tar.parent.mkdir(parents=True, exist_ok=True)
    with tarfile.open(output_tar, "w", format=tarfile.PAX_FORMAT) as archive:
        archive.add(sources_list_path, arcname="sources.list")
        for path in downloaded_upstreams:
            archive.add(path, arcname=f"upstream/{path.name}")
        for arcname, path in downloaded_assets:
            archive.add(path, arcname=arcname)
        for path in downloaded_debs:
            archive.add(path, arcname=f"sources/{path.name}")
        for path in sorted(project.rglob("*")):
            if path.is_symlink() or not path.is_file():
                continue
            rel = path.relative_to(project)
            if should_include_packaging(rel):
                archive.add(path, arcname=f"packaging/{rel.as_posix()}")

    print(f"Wrote corresponding source ({version}) -> {output_tar} ({output_tar.stat().st_size / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()
