#!/bin/sh
set -eu

out=$1
runtime=/tmp/runtime
mkdir -p "$runtime"

for deb in /in/debs/*.deb; do
    dpkg-deb -x "$deb" "$runtime"
done
tar -xzf /in/retroarch.tar.gz -C "$runtime"
tar -xzf /in/pcsx_rearmed.tar.gz -C "$runtime"

install -D -m 0755 /in/launch "$runtime/bin/launch"
install -D -m 0644 /in/config/defaults.cfg "$runtime/usr/share/gizlet-psx/defaults.cfg"
install -D -m 0644 /in/config/gizlet.cfg "$runtime/usr/share/gizlet-psx/gizlet.cfg"
install -D -m 0644 /in/config/core-options.cfg "$runtime/usr/share/gizlet-psx/core-options.cfg"
install -D -m 0644 /in/LICENSE "$runtime/usr/share/doc/runtime-psx/copyright"

mkdir -p "$runtime/usr/share/libretro/assets/rgui/font" "$runtime/usr/share/doc/retroarch-assets"
for f in /in/assets/bitmap*.bin /in/assets/bitmap*.txt; do
    install -m 0644 "$f" "$runtime/usr/share/libretro/assets/rgui/font/$(basename "$f")"
done
{
    cat <<'EOF'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: retroarch-assets
Source: https://github.com/libretro/retroarch-assets (tag v1.22.0, commit 76cc6cf03507429c5a136cb50d83a14e05430fcd)
Files: usr/share/libretro/assets/rgui/font/*
License: CC-BY-4.0, M+, OFL-1.1

=== rgui/font/bitmap10x10_chn.txt ===
EOF
    cat /in/assets/bitmap10x10_chn.txt
    printf '\n=== rgui/font/bitmap10x10_jpn.txt ===\n'
    cat /in/assets/bitmap10x10_jpn.txt
    printf '\n=== rgui/font/bitmap10x10_kor.txt ===\n'
    cat /in/assets/bitmap10x10_kor.txt
    printf '\n=== COPYING (CC-BY-4.0) ===\n'
    cat /in/assets/COPYING
} > "$runtime/usr/share/doc/retroarch-assets/copyright"
chmod 0644 "$runtime/usr/share/doc/retroarch-assets/copyright"

# /lib must be a real empty directory (never a symlink) so bin/launch mounts a
# tmpfs there and bind-mounts Runtime 1's ld-linux-aarch64.so.1 onto it.
rm -rf "$runtime/lib" "$runtime/lib64"
mkdir -p "$runtime/lib"

# Drop unneeded docs/manpages/info while preserving every package copyright/COPYING.
rm -rf "$runtime/usr/share/man" "$runtime/usr/share/info" "$runtime/usr/share/lintian" \
       "$runtime/usr/share/metainfo" "$runtime/usr/lib/aarch64-linux-gnu/pkgconfig"
find "$runtime/usr/share/doc" -type f ! -name 'copyright' ! -name 'COPYING' -delete 2>/dev/null || true
find "$runtime/usr/share/doc" -type d -empty -delete 2>/dev/null || true

mkdir -p "$runtime/etc" "$runtime/dev" "$runtime/proc" "$runtime/sys" \
    "$runtime/tmp" "$runtime/run" "$runtime/save" "$runtime/data/device/runtime/1"
cat > "$runtime/etc/ld.so.conf" <<'EOF'
/data/device/runtime/1/lib
/usr/lib/aarch64-linux-gnu
/lib/aarch64-linux-gnu
EOF
: > "$runtime/etc/asound.conf"
: > "$runtime/etc/resolv.conf"
chmod 0644 "$runtime/etc/ld.so.conf" "$runtime/etc/asound.conf" "$runtime/etc/resolv.conf"
chmod -R u-s,g-s "$runtime"

# Assert zero duplicate libc6 / Mesa / ALSA / PipeWire / SDL2 / Runtime 1 libraries.
forbidden=$(find "$runtime" \( \( -type f -o -type l \) \( \
    -name 'libfreetype.so*' -o -name 'libpng16.so*' -o \
    -name 'libc.so*' -o -name 'ld-linux-aarch64.so*' -o \
    -name 'libm.so*' -o -name 'libmvec.so*' -o -name 'libpthread.so*' -o \
    -name 'libdl.so*' -o -name 'librt.so*' -o -name 'libresolv.so*' -o \
    -name 'libutil.so*' -o -name 'libanl.so*' -o -name 'libBrokenLocale.so*' -o \
    -name 'libnss_*.so*' -o -name 'libnsl*.so*' -o -name 'libthread_db*.so*' -o \
    -name 'libstdc++*' -o -name 'libgcc_s*' -o \
    -name 'libEGL*' -o -name 'libGLES*' -o -name 'libGLX*' -o \
    -name 'libOpenGL*' -o -name 'libGLdispatch*' -o -name 'libglvnd*' -o \
    -name 'libgbm*' -o -name 'libdrm*' -o -name 'libgallium*' -o \
    -name 'libglapi*' -o -name 'libLLVM*' -o \
    -name 'libasound*' -o -name 'libpipewire*' -o -name 'libspa*' -o \
    -name 'libSDL2*' -o -name 'libSDL3*' -o -name 'libSDL*' -o \
    -name 'libudev*' -o -name 'libz.so*' -o -name 'libzstd*' -o -name 'libFLAC*' \
\) \) -o -type d -name 'dri' -o -type d -name 'gconv' -o -type d -name 'alsa-lib' \
   -o -path '*/share/alsa' -o -type d -name 'pipewire-0.3' -o -type d -name 'spa-0.2')
if [ -n "$forbidden" ]; then
    echo "ERROR: forbidden system libraries present in runtime.sqfs:" >&2
    echo "$forbidden" >&2
    exit 1
fi

absolute=$(find "$runtime" -type l -lname '/*')
[ -z "$absolute" ] || { echo "ERROR: absolute symlinks in runtime.sqfs: $absolute" >&2; exit 1; }

for required in \
    bin/launch \
    usr/bin/retroarch \
    usr/share/gizlet-psx/defaults.cfg \
    usr/share/gizlet-psx/gizlet.cfg \
    usr/share/gizlet-psx/core-options.cfg \
    usr/share/doc/retroarch/copyright \
    usr/share/doc/retroarch/COPYING \
    usr/share/doc/retroarch-assets/copyright \
    usr/share/doc/libretro-pcsx-rearmed/copyright \
    usr/share/doc/libretro-pcsx-rearmed/COPYING \
    usr/share/doc/runtime-psx/copyright \
    usr/lib/aarch64-linux-gnu/libretro/pcsx_rearmed_libretro.so \
    usr/share/libretro/info/pcsx_rearmed_libretro.info \
    usr/share/libretro/assets/rgui/font/bitmap10x10_eng.bin \
    usr/share/libretro/assets/rgui/font/bitmap10x10_chn.bin \
    usr/share/libretro/assets/rgui/font/bitmap10x10_jpn.bin \
    usr/share/libretro/assets/rgui/font/bitmap10x10_kor.bin \
    usr/share/libretro/assets/rgui/font/bitmap10x10_rus.bin \
    usr/share/libretro/assets/rgui/font/bitmap6x10_eng.bin \
    usr/share/libretro/assets/rgui/font/bitmap6x10_lse.bin \
    usr/share/libretro/assets/rgui/font/bitmap10x10_chn.txt \
    usr/share/libretro/assets/rgui/font/bitmap10x10_jpn.txt \
    usr/share/libretro/assets/rgui/font/bitmap10x10_kor.txt; do
    [ -e "$runtime/$required" ] || { echo "ERROR: missing $required in runtime" >&2; exit 1; }
done

epoch=$SOURCE_DATE_EPOCH
find "$runtime" -exec touch -h -d "@$epoch" {} +
unset SOURCE_DATE_EPOCH
mkdir -p "$(dirname "/out/$out")"
mksquashfs "$runtime" "/out/$out" -comp zstd -noappend -no-xattrs -all-root \
    -all-time "$epoch" -mkfs-time "$epoch" -no-progress -quiet
