#!/bin/sh
set -eu

out=$1
sysroot=/tmp/forky
. /in/build_sysroot.sh
trap 'teardown_forky_sysroot "$sysroot"' EXIT
setup_forky_sysroot "$sysroot" /in/debs

chroot "$sysroot" /usr/bin/env -i \
    PATH=/usr/sbin:/usr/bin:/sbin:/bin \
    HOME=/tmp \
    LC_ALL=C \
    TZ=UTC \
    SOURCE_DATE_EPOCH="$SOURCE_DATE_EPOCH" \
    /bin/sh -eu -c '
        mkdir -p /tmp/src
        tar --strip-components=1 -xzf /in/source/pcsx_rearmed.tar.gz -C /tmp/src
        cd /tmp/src

        jobs=$(nproc 2>/dev/null || echo 4)
        make -f Makefile.libretro -j"$jobs" \
            platform=unix \
            ARCH=aarch64 \
            DYNAREC=ari64 \
            BUILTIN_GPU=neon \
            HAVE_CHD=1 \
            USE_MINIZ=0 \
            HAVE_PHYSICAL_CDROM=0 \
            NDRC_THREAD=1 \
            USE_ASYNC_CDROM=1 \
            USE_ASYNC_GPU=1 \
            USE_ASYNC_SPU=1 \
            USE_LIBRETRO_VFS=1 \
            GIT_VERSION="-e18c574" \
            CFLAGS_LAST="-ffile-prefix-map=/tmp/src/= -mtune=cortex-a35" \
            EXTRA_LDFLAGS="-Wl,--as-needed" > /tmp/make.log 2>&1 || {
                tail -80 /tmp/make.log >&2
                exit 1
            }

        [ -f pcsx_rearmed_libretro.so ] || { echo "missing pcsx_rearmed_libretro.so" >&2; exit 1; }

        # Verify ARM64 Dynarec (ari64), ARM64 NEON GPU, ARM64 GTE, and CHD/LZMA objects were built.
        for obj in \
            obj/libretro-unix-aarch64/libpcsxcore/new_dynarec/new_dynarec.o \
            obj/libretro-unix-aarch64/libpcsxcore/new_dynarec/linkage_arm64.o \
            obj/libretro-unix-aarch64/plugins/gpu_neon/psx_gpu/psx_gpu_arm64_neon.o \
            obj/libretro-unix-aarch64/libpcsxcore/gte_arm64.o \
            obj/libretro-unix-aarch64/deps/libchdr/src/libchdr_chd.o \
            obj/libretro-unix-aarch64/deps/libchdr/deps/lzma-26.02/Asm/arm64/LzmaDecOpt.o; do
            [ -f "$obj" ] || { echo "missing expected ARM64 object $obj" >&2; cat /tmp/make.log >&2; exit 1; }
        done

        strip --strip-unneeded pcsx_rearmed_libretro.so

        readelf -h pcsx_rearmed_libretro.so | grep -q "Machine:.*AArch64"
        needed=$(readelf -dW pcsx_rearmed_libretro.so | sed -n "s/.*(NEEDED).*\[\(.*\)\]/\1/p" | tr "\n" " ")
        echo "pcsx_rearmed DT_NEEDED: $needed"
        for req in libc.so.6 libz.so.1; do
            case "$needed" in
                *"$req"*) ;;
                *) echo "missing expected DT_NEEDED $req in pcsx_rearmed_libretro.so" >&2; exit 1 ;;
            esac
        done
        for bad in libX11 libwayland libQt libavcodec libpulse libvulkan libSDL2 libasound libstdc++; do
            case "$needed" in
                *"$bad"*) echo "unexpected DT_NEEDED $bad in pcsx_rearmed_libretro.so" >&2; exit 1 ;;
            esac
        done

        syms=$(nm -D --defined-only pcsx_rearmed_libretro.so)
        for sym in retro_init retro_deinit retro_get_system_info retro_get_system_av_info retro_load_game retro_run; do
            printf "%s\n" "$syms" | grep -Eq "[[:space:]]${sym}$" || {
                echo "pcsx_rearmed_libretro.so missing exported symbol $sym" >&2
                exit 1
            }
        done

        mkdir -p /tmp/stage/usr/lib/aarch64-linux-gnu/libretro /tmp/stage/usr/share/doc/libretro-pcsx-rearmed
        install -m 0755 pcsx_rearmed_libretro.so /tmp/stage/usr/lib/aarch64-linux-gnu/libretro/pcsx_rearmed_libretro.so
        install -m 0644 COPYING /tmp/stage/usr/share/doc/libretro-pcsx-rearmed/COPYING
        {
            printf "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\n"
            printf "Upstream-Name: PCSX ReARMed (libretro)\n"
            printf "Source: https://github.com/libretro/pcsx_rearmed\n\n"
            printf "Files: *\n"
            printf "License: GPL-2.0-or-later\n\n"
            printf "Files: deps/libchdr/*\n"
            printf "License: BSD-3-Clause\n\n"
            printf "Files: deps/libchdr/deps/lzma-26.02/*\n"
            printf "License: Public-Domain\n\n"
            printf "Files: deps/libchdr/deps/zstd-1.5.7/*\n"
            printf "License: BSD-3-Clause\n\n"
            printf "Files: deps/libretro-common/*\n"
            printf "License: MIT\n\n"
            cat AUTHORS
        } > /tmp/stage/usr/share/doc/libretro-pcsx-rearmed/copyright
        chmod 0644 /tmp/stage/usr/share/doc/libretro-pcsx-rearmed/copyright
    '

mkdir -p "$(dirname "/out/$out")"
tar --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@$SOURCE_DATE_EPOCH" -I 'gzip -n' -cf "/out/$out" -C "$sysroot/tmp/stage" usr
