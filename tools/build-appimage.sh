#!/usr/bin/env bash
# Builds dist/uykusuz-<version>-linux-x86_64.AppImage and dist/SHA256SUMS on
# this machine with the distro's Qt; no container (decision of 2026-12-02,
# glibc floor = the build host's). The version comes from kunye.toml.
#
# Gate: zero compiler warnings, every ctest test run and passed. The AppDir
# keeps only an allowlist of Qt plugins (plugin-qt copies whole plugin folders,
# which on a KDE host drags in KDE image formats and KF6), libraries nothing
# needs any more are dropped, and tests/appimage_smoke.sh checks the result
# before it is moved to dist/.
#
# Tools are pinned and downloaded once into .appimage-tools/; a file whose
# sha256 does not match is refused, never used.
#
#   tools/build-appimage.sh
set -euo pipefail
IFS=$'\n\t'

ROOT=$(cd "$(dirname "$0")/.." && pwd)
readonly ROOT
readonly TOOLS="$ROOT/.appimage-tools"
readonly BUILD="$ROOT/build/appimage"
readonly APPDIR="$BUILD/AppDir"

# Pinned release assets, checked 2026-12-02 against the sha256 digest GitHub
# lists for each asset (api.github.com/repos/<owner>/<repo>/releases). The
# plugin-qt asset predates those digests; its hash is from a download of
# 2026-12-02 (CI upload of tag commit ce5291e).
readonly GH=https://github.com
readonly LINUXDEPLOY_URL=$GH/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage
readonly LINUXDEPLOY_SHA=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
readonly PLUGIN_QT_URL=$GH/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage
readonly PLUGIN_QT_SHA=15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
readonly APPIMAGETOOL_URL=$GH/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage
readonly APPIMAGETOOL_SHA=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
readonly RUNTIME_URL=$GH/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
readonly RUNTIME_SHA=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
readonly RUNTIME_SIG_SHA=de8262d60b5f82bcff11b77598aedef86d2c375fc246d6a675f6cac68b6dfda7
# The type2-runtime signing key as committed in its repository (177b320,
# 2024-05-05; the README names it the release signing key).
readonly RUNTIME_KEY_URL=https://raw.githubusercontent.com/AppImage/type2-runtime/20251108/signing-pubkey.asc
readonly RUNTIME_KEY_SHA=db8b615eb5bbf5e8418d52906b4a492960926370e2c5041ad6acaccda56ef0c6
readonly RUNTIME_KEY_FPR=570C77ACEA40C0F1B758902CBF96CCA56490F695

# Qt plugins the app ships with (relative to the plugins folder): X11 and
# Wayland (xdg-shell, Qt's own decorations), input methods, SVG icons, TLS for
# the update check. Everything else plugin-qt copied is removed.
readonly KEEP_PLUGINS=(
  platforms/libqxcb.so
  platforms/libqwayland.so
  xcbglintegrations/libqxcb-egl-integration.so
  xcbglintegrations/libqxcb-glx-integration.so
  wayland-shell-integration/libxdg-shell.so
  wayland-decoration-client/libbradient.so
  wayland-decoration-client/libadwaita.so
  wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
  platforminputcontexts/libcomposeplatforminputcontextplugin.so
  platforminputcontexts/libibusplatforminputcontextplugin.so
  imageformats/libqsvg.so
  iconengines/libqsvgicon.so
  tls/libqopensslbackend.so
  tls/libqcertonlybackend.so
)
# Loaded from the host instead, so OpenSSL keeps getting security updates.
readonly HOST_LIBS=(libssl.so.3 libcrypto.so.3)

log() { printf '%s %s\n' "$(date -Is)" "$*" >&2; }
die() {
  log "ERROR: $*"
  exit 1
}

TMP_DIRS=()
cleanup() { rm -rf "${TMP_DIRS[@]}"; }
trap cleanup EXIT

kunye() { # kunye <key>: a top-level string value from kunye.toml
  sed -n "s/^$1 = \"\\([^\"]*\\)\"\$/\\1/p" "$ROOT/kunye.toml" | head -n 1
}

fetch() { # fetch <file> <url> <sha256>
  local dest="$TOOLS/$1"
  if [[ ! -e $dest ]]; then
    log "downloading $2"
    mkdir -p "$TOOLS"
    curl -fsSL --proto '=https' --tlsv1.2 -o "$dest.part" "$2"
    mv "$dest.part" "$dest"
  fi
  printf '%s  %s\n' "$3" "$dest" | sha256sum --check --quiet - ||
    die "$dest does not match its pinned sha256; delete it to download again"
}

verify_runtime_signature() {
  local home
  home=$(mktemp -d)
  TMP_DIRS+=("$home")
  gpg --homedir "$home" --batch --quiet --import "$TOOLS/signing-pubkey.asc" 2> /dev/null
  gpg --homedir "$home" --batch --status-fd 1 \
    --verify "$TOOLS/runtime-x86_64.sig" "$TOOLS/runtime-x86_64" 2> /dev/null |
    grep -q "^\[GNUPG:\] VALIDSIG $RUNTIME_KEY_FPR " ||
    die "runtime-x86_64: no valid signature by $RUNTIME_KEY_FPR"
  gpgconf --homedir "$home" --kill all 2> /dev/null || true
}

build_and_test() {
  rm -rf "${BUILD:?}"
  mkdir -p "$BUILD"
  cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release 2>&1 | tee "$BUILD/configure.log"
  cmake --build "$BUILD" --parallel "$(nproc)" 2>&1 | tee "$BUILD/build.log"
  local warnings
  warnings=$(cat "$BUILD/configure.log" "$BUILD/build.log" | grep -c -E 'warning:|CMake Warning' || true)
  log "compiler/CMake warnings: $warnings"
  ((warnings == 0)) || die "$warnings warning(s); see $BUILD/build.log"
  ctest --test-dir "$BUILD" --output-on-failure 2>&1 | tee "$BUILD/ctest.log"
  ! grep -q -E '\*\*\*Skipped|Not Run' "$BUILD/ctest.log" ||
    die "a test was skipped; the release gate needs every test to run"
}

deploy() {
  install -Dm755 "$BUILD/uykusuz" "$APPDIR/usr/bin/uykusuz"
  install -Dm644 "$ROOT/resources/net.kaktusdev.uykusuz.metainfo.xml" \
    "$APPDIR/usr/share/metainfo/net.kaktusdev.uykusuz.metainfo.xml"
  # svg: the binary does not link QtSvg itself, so plugin-qt would skip the SVG
  # icon engine. waylandcompositor: plugin-qt's switch for the wayland-* plugin
  # folders (the client ones are kept, see KEEP_PLUGINS).
  (cd "$BUILD" && PATH="$TOOLS:$PATH" APPIMAGE_EXTRACT_AND_RUN=1 \
    QMAKE="$(command -v qmake6)" EXTRA_QT_MODULES="svg;waylandcompositor" \
    EXTRA_PLATFORM_PLUGINS="libqwayland.so" \
    "$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/uykusuz" \
    --desktop-file "$ROOT/uykusuz.desktop" \
    --icon-file "$ROOT/resources/uykusuz.svg" --plugin qt)
}

prune() {
  local -A keep=() need=()
  local p f n
  for p in "${KEEP_PLUGINS[@]}"; do keep[$p]=1; done
  while IFS= read -r f; do
    [[ -n ${keep[${f#"$APPDIR/usr/plugins/"}]:-} ]] || rm -f "$f"
  done < <(find "$APPDIR/usr/plugins" -name '*.so')
  find "$APPDIR/usr/plugins" -type d -empty -delete
  for p in "${KEEP_PLUGINS[@]}"; do
    [[ -e $APPDIR/usr/plugins/$p ]] || die "plugin-qt did not deploy $p"
  done
  for n in "${HOST_LIBS[@]}"; do rm -f "$APPDIR/usr/lib/$n"; done

  # Keep only libraries reachable over DT_NEEDED from the binary and plugins.
  local -a queue=("$APPDIR/usr/bin/uykusuz")
  mapfile -t -O 1 queue < <(find "$APPDIR/usr/plugins" -name '*.so')
  while ((${#queue[@]})); do
    f=${queue[-1]}
    unset 'queue[-1]'
    while IFS= read -r n; do
      if [[ -e $APPDIR/usr/lib/$n && -z ${need[$n]:-} ]]; then
        need[$n]=1
        queue+=("$APPDIR/usr/lib/$n")
      fi
    done < <(readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]$/\1/p')
  done
  for f in "$APPDIR"/usr/lib/*; do
    [[ -n ${need[${f##*/}]:-} ]] || rm -f "$f"
  done
}

# Licence texts, each bundled library's Debian copyright file, and the notice
# with the source offer (LGPL-3 section 4 / GPL-3 section 6), all generated
# from what is actually in the AppDir. Every licence text a copyright file
# points at (/usr/share/common-licenses/<name>, also as .../{a,b,c}) is copied
# from the host; a missing one stops the build.
write_licences() {
  local doc="$APPDIR/usr/share/doc/uykusuz"
  local plugins homepage qt os rel pkg src name
  local -a refs
  plugins=$(qmake6 -query QT_INSTALL_PLUGINS)
  homepage=$(kunye homepage)
  qt=$(qmake6 -query QT_VERSION)
  os=$(sed -n 's/^PRETTY_NAME="\{0,1\}\([^"]*\)"\{0,1\}$/\1/p' /etc/os-release)
  rm -rf "$APPDIR/usr/share/doc"
  mkdir -p "$doc/third-party"
  install -m644 "$ROOT/LICENSE" "$doc/LICENSE"
  install -m644 /usr/share/common-licenses/LGPL-3 "$doc/LGPL-3"
  install -m644 /usr/share/common-licenses/GPL-3 "$doc/GPL-3"
  {
    cat << EOF
Uykusuz $VERSION AppImage - third-party notice

Uykusuz itself is MIT licensed (LICENSE). This AppImage also contains
shared libraries from $os packages, built from unmodified Ubuntu sources;
stripped and RUNPATH set by linuxdeploy. Among them is
Qt $qt, used under the GNU Lesser General Public License version 3 (LGPL-3;
it builds on GPL-3, both are in this folder). The licence and copyright notice
of every bundled library is in third-party/<package>/copyright. Licence texts
those files reference as /usr/share/common-licenses/<name> are in this folder
under the same name.

The libraries are separate files under usr/lib and usr/plugins. Extract them
with "--appimage-extract", replace any of them (for example with a modified
Qt build of the same version) and start squashfs-root/AppRun.

Source code: every bundled library is built from the Ubuntu source package
listed below, at the listed version, available from
https://launchpad.net/ubuntu/+source/<source package>/<version>.
Written offer, valid for at least three years from this release: anyone who
has this AppImage can get the complete corresponding source code of any
bundled library from the author at no charge. Ask at $homepage.

Bundled file / Ubuntu binary package / source package and version:
EOF
    while IFS= read -r rel; do
      if [[ $rel == usr/plugins/* ]]; then
        pkg=$(dpkg -S "$plugins/${rel#usr/plugins/}" || true)
      else
        pkg=$(dpkg -S "*/x86_64-linux-gnu/*${rel##*/}" | grep -m 1 -E "/${rel##*/}\$" || true)
      fi
      pkg=${pkg%%:*}
      [[ -n $pkg ]] || die "no package owns $rel"
      src=$(dpkg-query -W -f '${source:Package} ${source:Version}' "$pkg")
      printf '%s  %s  %s\n' "$rel" "$pkg" "$src"
      mkdir -p "$doc/third-party/$pkg"
      cp "/usr/share/doc/$pkg/copyright" "$doc/third-party/$pkg/copyright"
    done < <(cd "$APPDIR" && find usr/lib usr/plugins -name '*.so*' | sort)
  } > "$doc/NOTICE"

  # Names are [A-Za-z0-9.+-] items, comma-separated inside braces; a name
  # that is empty, starts with '.' or holds '/' would leave the licence folder.
  mapfile -t refs < <(grep -rhoE \
    'common-licenses/(\{[A-Za-z0-9.+-]+(,[A-Za-z0-9.+-]+)*\}|[A-Za-z0-9][A-Za-z0-9.+-]*)' \
    "$doc/third-party" | sed -e 's|^common-licenses/||' -e 's/[{}]//g' | tr ',' '\n' |
    sed -e 's/\.*$//' | sort -u)
  ((${#refs[@]})) || die "no copyright file references /usr/share/common-licenses"
  for name in "${refs[@]}"; do
    [[ -n $name && $name != .* && $name != */* ]] ||
      die "a copyright file references an unsafe licence name: '$name'"
    [[ -f /usr/share/common-licenses/$name ]] ||
      die "a copyright file references /usr/share/common-licenses/$name; not on this host"
    install -m644 "/usr/share/common-licenses/$name" "$doc/$name"
  done
  log "licence texts: $(printf '%s ' "${refs[@]}")"
}

main() {
  (($# == 0)) || die "usage: tools/build-appimage.sh (no arguments)"
  VERSION=$(kunye version)
  [[ $VERSION =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "kunye.toml: no version"
  readonly VERSION
  local name="uykusuz-$VERSION-linux-x86_64.AppImage"

  fetch linuxdeploy-x86_64.AppImage "$LINUXDEPLOY_URL" "$LINUXDEPLOY_SHA"
  fetch linuxdeploy-plugin-qt-x86_64.AppImage "$PLUGIN_QT_URL" "$PLUGIN_QT_SHA"
  fetch appimagetool-x86_64.AppImage "$APPIMAGETOOL_URL" "$APPIMAGETOOL_SHA"
  fetch runtime-x86_64 "$RUNTIME_URL" "$RUNTIME_SHA"
  fetch runtime-x86_64.sig "$RUNTIME_URL.sig" "$RUNTIME_SIG_SHA"
  fetch signing-pubkey.asc "$RUNTIME_KEY_URL" "$RUNTIME_KEY_SHA"
  verify_runtime_signature
  chmod +x "$TOOLS"/*.AppImage

  build_and_test
  deploy
  prune
  write_licences

  # No -u/-g: no update information. --runtime-file: nothing is downloaded.
  (cd "$BUILD" && ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 \
    "$TOOLS/appimagetool-x86_64.AppImage" --runtime-file "$TOOLS/runtime-x86_64" \
    "$APPDIR" "$BUILD/$name")
  sh "$ROOT/tests/appimage_smoke.sh" "$BUILD/$name" "$VERSION" 2>&1 | tee "$BUILD/smoke.log"

  mkdir -p "$ROOT/dist"
  mv "$BUILD/$name" "$ROOT/dist/$name"
  (cd "$ROOT/dist" && sha256sum "$name" > SHA256SUMS && sha256sum --check SHA256SUMS)
  log "done: dist/$name ($(du -h "$ROOT/dist/$name" | cut -f1))"
}

main "$@"
