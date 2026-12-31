# Gizlet PlayStation Runtime (`io.gizlet.runtime-psx`)

Shared Schema 3 `kind = "runtime"` PlayStation (`psx`) runtime for Gizlet OS (`Runtime 1`, Debian `forky` arm64 ABI), pairing RetroArch `1.22.2` with the open-source [`libretro/pcsx_rearmed`](https://github.com/libretro/pcsx_rearmed) core compiled with ARM64 Ari64 Dynarec, ARM64 NEON GPU, and CHD/PBP/CUE+BIN/M3U disc support. Built reproducibly with Bazel and `@gizlet_os` (`libkrun` on Apple Silicon macOS, Linux namespaces on ARM64 Linux).

Invariants for contributors: [AGENTS.md](AGENTS.md). Cross-repo runtime contract: [gizlet/skill `runtimes.md`](https://github.com/gizlet/skill/blob/main/skills/gizlet-dev/references/runtimes.md).

## Using it from an app

A PlayStation homebrew or local-asset shell app names this runtime as its `runner` and points `entry` at the disc image or executable:

```toml
platform = "psx"

[[packages]]
target = "aarch64-unknown-linux-gnu"
tier = "lite"
runner = "github.com/gizlet/runtime-psx"
entry = "rom/game.chd"
```

Supported disc/image extensions (auto-detected without `--core`, case-insensitive): `.pbp`, `.chd`, `.cue`, `.bin`, `.m3u`, `.iso`, `.img`, `.ccd`, `.toc`, `.cbn`, `.mdf`, `.exe`, `.psf`. Explicit `--core` aliases (`pcsx_rearmed`, `pcsx-rearmed`, `psx`, `ps1`) are also accepted.

## Runner Contract

```sh
bin/launch run --dir=<rom_dir> --entry=<rom_relpath> --save=<save_dir> [-- [--core pcsx_rearmed] [retroarch args...]]
bin/launch --version | --help
```

- `--entry` must be a canonical relative POSIX path inside `--dir`.
- `--dir` and `--save` fall back to `GIZLET_PAYLOAD_ROOT`/`GIZLET_APP_DIR` and `GIZLET_SAVE_DIR`.
- Inside the container, content is read-only at `/run/content` and `--save` is writable at `/save`. All RetroArch config, memory cards (`.srm`/`.mcd` under `/save/saves`), save states, screenshots, logs, and `HOME`/XDG dirs live under `/save`.
- **Custom BIOS / Chinese-font BIOS directory isolation**: RetroArch's `system_directory` points to `/save/system`. When `/run/content/bios/` exists as a real directory in the content tree, `bin/launch` stages regular files from `/run/content/bios/<name>` into `/save/system/<name>` as read-only symlinks only when `/save/system/<name>` does not already exist. User-supplied BIOS files in `/save/system` are never overwritten, symlinks/subdirectories inside `/run/content/bios/` are ignored, and HLE BIOS fallback (`pcsx_rearmed_bios = "auto"`) remains enabled when no BIOS file is present. This repository ships no copyrighted BIOS or game files.
- Controller mapping comes from `gizlet input resolve --sh` (with built-in R36S DualShock fallback).
- `SIGTERM`/`SIGINT` are forwarded and the entire PID namespace is reaped on exit.
- `/run/pipewire` is bound read-only when present, and `PIPEWIRE_*`/`SPA_PLUGIN_DIR` point into Runtime 1.

## What `runtime.sqfs` Contains

- **RetroArch `1.22.2+dfsg-3`**: built from pinned Debian `forky` source (`20261208T000000Z`) with KMSDRM, EGL, GLES3, udev, ALSA, FreeType, zlib, and LAN-only Netplay / local UDP command interface (`READ_CORE_RAM`) (without X11/Wayland/Qt/SDL/FFmpeg/Vulkan/PulseAudio/TLS). Defaults live in `/usr/share/gizlet-psx/` (`defaults.cfg`, `gizlet.cfg`, `core-options.cfg`).
- **`pcsx_rearmed_libretro.so`**: built from pinned upstream `libretro/pcsx_rearmed` (`e18c57469424764a191275868fa292da5899cb42`) with `platform=unix`, `ARCH=aarch64`, `DYNAREC=ari64`, `NDRC_THREAD=1`, `BUILTIN_GPU=neon`, `HAVE_CHD=1`, `USE_MINIZ=0` (linking Runtime 1 `libz.so.1`), `USE_ASYNC_CDROM=1`, `USE_ASYNC_GPU=1`, `USE_ASYNC_SPU=1`, `HAVE_PHYSICAL_CDROM=0`, tuned for RK3326 (`-mtune=cortex-a35`).
- **`libretro-core-info`**, **`libxkbcommon0`**, **`libxxhash0`**, **`xkb-data`** from pinned Debian `forky` (`20261208T000000Z`).
- **No duplicate system libraries**: `libc6`, `ld-linux-aarch64.so.1`, `libstdc++`, `libgcc_s`, Mesa/GLVND/GBM/DRM/LLVM, ALSA, PipeWire, SDL, `libudev`, `zlib`, `zstd`, `FLAC`, `freetype`, `libpng16`, and `gconv` are never bundled; `runtime/build_runtime.sh` fails the build if any appear.

## Build, Test, and Package

```sh
./scripts/dev.sh test      # Shell syntax checks + bazel test //... (C unit tests + dlopen probe + QEMU Cortex-A35 120-frame HLE smoke + UID 20001 / BIOS / PipeWire E2E)
./scripts/dev.sh build     # Build //runtime:retroarch, //runtime:pcsx_rearmed, //runtime:launcher, //runtime:runtime
./scripts/dev.sh package   # Build dist/*.gzl, dist/sources/*-NOTICE.md and *-source.tar
./scripts/dev.sh smoke     # ARM64 Linux host root + non-root + UID 20001 .gzl smoke test
./scripts/ci.sh            # test, then package, then smoke
```

## Licensing and Corresponding Source

- `bin/launch` and packaging scripts in this repository are licensed under the MIT License (`LICENSE`).
- RetroArch (`GPL-3.0-or-later`), PCSX ReARMed (`GPL-2.0-or-later`, with vendored `libchdr`/BSD-3-Clause, `lzma`/Public-Domain, `zstd`/BSD-3-Clause, `libretro-common`/MIT), and Debian runtime libraries keep their upstream licenses under `/usr/share/doc/<package>/` inside `runtime.sqfs`.
- Full notices (`*-NOTICE.md`) and corresponding source archives (`*-source.tar`, including the pinned upstream `pcsx_rearmed` tarball and all Debian source packages) are attached to each release.
