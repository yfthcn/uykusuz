#!/bin/sh
# SPDX-FileCopyrightText: 2026 kaktusdev
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Checks a built AppImage before release: what is bundled (no host desktop
# plugins, no system libraries, nothing unresolved), the licence files (with
# every licence text a copyright file references), no
# embedded update information, and --version / paths / install / uninstall on
# a throwaway HOME, once mounted and once with APPIMAGE_EXTRACT_AND_RUN=1.
# `install` must copy the AppImage itself, not the binary inside the mount.
#
# HOME, every XDG base and TMPDIR point into a temporary folder; D-Bus and
# display variables are cleared so nothing reaches the real desktop session.
#
#   sh tests/appimage_smoke.sh dist/uykusuz-2.1.0-linux-x86_64.AppImage 2.1.0
set -eu
AI=${1:?usage: appimage_smoke.sh <AppImage> <expected version>}
VERSION=${2:?usage: appimage_smoke.sh <AppImage> <expected version>}
case "$AI" in /*) ;; *) AI="$PWD/$AI" ;; esac
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
fail=0

check() {   # check <name> <expected> <actual>
    if [ "$2" = "$3" ]; then
        echo "ok   - $1"
    else
        echo "FAIL - $1: expected '$2', got '$3'"
        fail=1
    fi
}

# ---- static: the squashfs contents ----
(cd "$WORK" && "$AI" --appimage-extract > /dev/null)
ROOT="$WORK/squashfs-root"

for f in usr/bin/uykusuz uykusuz.desktop \
    usr/share/metainfo/net.kaktusdev.uykusuz.metainfo.xml \
    usr/plugins/platforms/libqxcb.so usr/plugins/platforms/libqwayland.so \
    usr/plugins/wayland-shell-integration/libxdg-shell.so \
    usr/plugins/iconengines/libqsvgicon.so usr/plugins/imageformats/libqsvg.so \
    usr/plugins/tls/libqopensslbackend.so \
    usr/share/doc/uykusuz/LICENSE usr/share/doc/uykusuz/NOTICE \
    usr/share/doc/uykusuz/LGPL-3 usr/share/doc/uykusuz/GPL-3 \
    usr/share/doc/uykusuz/LGPL-2.1 usr/share/doc/uykusuz/third-party/appimage-runtime-licences.txt \
    usr/share/doc/uykusuz/third-party/qt/licences/qtbase/src/3rdparty/forkfd/qt_attribution.json \
    usr/share/doc/uykusuz/third-party/qt/licences/qtbase/src/3rdparty/forkfd/LICENSE; do
    [ -e "$ROOT/$f" ] && s=present || s=missing
    check "bundled: $f" present "$s"
done

# Every licence text a bundled copyright file points at as
# /usr/share/common-licenses/<name> (or .../{a,b,c}) ships in the doc folder.
DOC="$ROOT/usr/share/doc/uykusuz"
# Names are [A-Za-z0-9.+-] items, comma-separated inside braces.
refs=$(grep -rhoE \
    'common-licenses/(\{[A-Za-z0-9.+-]+(,[A-Za-z0-9.+-]+)*\}|[A-Za-z0-9][A-Za-z0-9.+-]*)' \
    "$DOC/third-party" |
    sed -e 's|^common-licenses/||' -e 's/[{}]//g' | tr ',' '\n' | sed -e 's/\.*$//' | sort -u)
[ -n "$refs" ] && s=found || s=none
check "copyright files reference licence texts" found "$s"
while IFS= read -r name; do
    case "$name" in
        '' | .* | */*) check "licence name is safe: '$name'" safe unsafe; continue ;;
    esac
    [ -f "$DOC/$name" ] && s=present || s=missing
    check "licence text: $name" present "$s"
done <<EOF
$refs
EOF

echo "# bundled libraries and plugins"
(cd "$ROOT" && find usr/lib usr/plugins -name '*.so*' | sort | sed 's/^/#   /')

# Host desktop integration (KDE theme/style, KDE image formats, KF6,
# layer-shell-qt) must not ride along; neither may the libraries every target
# system provides itself (glibc, libstdc++, GL, X11/xcb core, fonts) nor
# OpenSSL, which stays the host's so it gets security updates.
leaks=$(cd "$ROOT" && find usr -name '*.so*' | while IFS= read -r f; do
    case "${f##*/}" in
        *KF6* | kimg_* | *KDE* | *Plasma* | *plasma* | breeze* | oxygen* | \
            *LayerShellQt* | liblayer-shell.so | *VirtualKeyboard* | \
            *virtualkeyboard* | libQt6Quick* | libQt6Qml* | \
            ld-linux* | libc.so* | libm.so* | libdl.so* | libpthread.so* | \
            librt.so* | libresolv.so* | libgcc_s.so* | libstdc++.so* | \
            libGL.so* | libGLX.so* | libEGL.so* | libOpenGL.so* | \
            libGLdispatch.so* | libdrm.so* | libgbm.so* | libX11.so* | \
            libxcb.so.1* | libwayland-client.so* | libfontconfig.so* | \
            libfreetype.so* | libharfbuzz.so* | libssl.so* | libcrypto.so*)
            echo "$f" ;;
    esac
done)
check "no host desktop plugins or system libraries bundled" "" "$leaks"

unresolved=$(find "$ROOT/usr/bin" "$ROOT/usr/lib" "$ROOT/usr/plugins" -type f \
    -exec sh -c 'for f; do
        file -b "$f" | grep -q "^ELF" || continue
        ldd "$f" 2>&1 | grep "not found" | sed "s|^|${f##*/}: |"
    done' sh {} +)
# ldd reports a missing symbol version (a too old libstdc++) on stderr.
check "every bundled ELF resolves its libraries" "" "$unresolved"

# appimagetool ran without -u/-g: the .upd_info section stays all zeros.
upd=$(readelf -x .upd_info "$AI" | awk '/^ *0x/ { print $2 $3 $4 $5 }' | tr -d '0\n')
check "no update information embedded" "" "$upd"

# ---- runtime: a throwaway HOME, mounted and extract-and-run ----
roundtrip() {   # roundtrip <label>; runs in a subshell with its own HOME
    H="$WORK/home-$1"
    mkdir -p "$H/runtime" "$H/tmp"
    chmod 700 "$H/runtime"
    export HOME="$H" XDG_CONFIG_HOME="$H/.config" XDG_STATE_HOME="$H/.local/state" \
        XDG_DATA_HOME="$H/.local/share" XDG_CACHE_HOME="$H/.cache" \
        XDG_RUNTIME_DIR="$H/runtime" TMPDIR="$H/tmp" \
        QT_QPA_PLATFORM=offscreen LC_ALL=C.UTF-8
    unset DBUS_SESSION_BUS_ADDRESS DISPLAY WAYLAND_DISPLAY APPIMAGE APPDIR
    installed="$H/.local/bin/uykusuz"
    fail=0   # this subshell's own verdict; the static checks report outside

    check "$1: --version" "uykusuz $VERSION" "$("$AI" --version 2>&1)"
    "$AI" --lang en help > /dev/null 2>&1 && s=0 || s=$?
    check "$1: help exit code" 0 "$s"
    check "$1: paths before install" missing \
        "$("$AI" --lang en paths | awk '$1 == "binary" { print $2 }')"
    "$AI" --lang en install > "$WORK/install-$1.log" 2>&1 && s=0 || s=$?
    check "$1: install exit code" 0 "$s"
    cmp -s "$AI" "$installed" && s=same || s=different
    check "$1: installed binary is the AppImage" same "$s"
    check "$1: installed binary runs" "uykusuz $VERSION" "$("$installed" --version 2>&1)"
    grep -qx "Exec=\"$installed\"" "$XDG_DATA_HOME/applications/uykusuz.desktop" \
        && s=0 || s=$?
    check "$1: .desktop Exec is the installed path" 0 "$s"
    "$installed" --lang en uninstall --yes > "$WORK/uninstall-$1.log" 2>&1 && s=0 || s=$?
    check "$1: uninstall --yes exit code" 0 "$s"
    check "$1: no traces after uninstall" "" \
        "$(find "$H" -path "$H/tmp" -prune -o -iname '*uykusuz*' -print)"
    [ "$fail" = 0 ] || cat "$WORK/install-$1.log" "$WORK/uninstall-$1.log"
    exit "$fail"
}

# A container has no FUSE: its caller sets APPIMAGE_EXTRACT_AND_RUN.
if [ -n "${APPIMAGE_EXTRACT_AND_RUN:-}" ]; then
    echo "skip - mounted: APPIMAGE_EXTRACT_AND_RUN is set"
else
    (roundtrip mounted) || fail=1
fi
(APPIMAGE_EXTRACT_AND_RUN=1 && export APPIMAGE_EXTRACT_AND_RUN && roundtrip extract-and-run) \
    || fail=1

exit "$fail"
