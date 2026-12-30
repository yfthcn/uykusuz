# syntax=docker/dockerfile:1@sha256:572cebbc2b15e6f84c077742952674889cb63cd5e9b80abdffcbe587b6f19183
# SPDX-FileCopyrightText: 2026 kaktusdev
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Release build environment: Ubuntu 26.04 with the latest stable GCC, CMake and
# Qt. Every download is pinned by sha256; Ubuntu packages are the current ones,
# checked by apt's signatures.

FROM ubuntu:26.04@sha256:a8417def3fc37c2d8cf513fe69ef871d415a45a27847779fae461c5047710edd AS base
ENV DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8

# GCC 16.2.0: tarball checked 2026-12-30 against gcc.gnu.org's sha512.sum and
# its signature (key 7F74F97C103468EE5D750B583AB00996FC26A641, listed on
# gcc.gnu.org/mirrors.html).
FROM base AS gcc
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential flex bison libgmp-dev libmpfr-dev libmpc-dev libzstd-dev zlib1g-dev xz-utils
ADD --checksum=sha256:e6738e29597f733270731aa90600f37ffdc045079dfc27ec7e8192cc81085c3e \
    https://gcc.gnu.org/pub/gcc/releases/gcc-16.2.0/gcc-16.2.0.tar.xz /src/gcc.tar.xz
ARG JOBS=6
RUN mkdir /src/gcc /src/build && tar -xJf /src/gcc.tar.xz -C /src/gcc --strip-components=1 \
 && cd /src/build \
 && /src/gcc/configure --prefix=/opt/gcc --enable-languages=c,c++ --disable-multilib \
      --disable-nls --enable-default-pie --enable-default-ssp --with-system-zlib \
      --build=x86_64-linux-gnu --host=x86_64-linux-gnu --target=x86_64-linux-gnu \
 && make -j"$JOBS" && make install-strip \
 && /opt/gcc/bin/g++ --version

# Same runtime libraries as a plain Ubuntu 26.04, so a program that needs a
# newer libstdc++ than the distribution has fails here and not at the user.
FROM base AS toolchain
RUN apt-get update && apt-get upgrade -y && apt-get install -y --no-install-recommends \
      ca-certificates binutils libc6-dev libgmp10 libmpfr6 libmpc3 libzstd1 zlib1g-dev \
      ninja-build pkgconf perl python3 patch unzip xz-utils file gpg curl \
      dbus-daemon desktop-file-utils appstream procps \
      libdbus-1-dev libssl-dev libpcre2-dev libdouble-conversion-dev libpng-dev \
      libfontconfig-dev libfreetype-dev libharfbuzz-dev libwayland-dev libwayland-bin \
      libx11-dev libx11-xcb-dev libxext-dev libxfixes-dev libxi-dev libxrender-dev \
      libxkbcommon-dev libxkbcommon-x11-dev libxcb1-dev libxcb-cursor-dev \
      libxcb-icccm4-dev libxcb-image0-dev libxcb-keysyms1-dev libxcb-randr0-dev \
      libxcb-render-util0-dev libxcb-shape0-dev libxcb-shm0-dev libxcb-sync-dev \
      libxcb-util-dev libxcb-xfixes0-dev libxcb-xinput-dev libxcb-xkb-dev
COPY --from=gcc /opt/gcc /opt/gcc
ADD --checksum=sha256:0a00a79ae6bf9f829d9b88a9b1a770db7a5d6fc188cc18cdec698916ec9c257a \
    https://github.com/Kitware/CMake/releases/download/v4.5.2/cmake-4.5.2-linux-x86_64.tar.gz /src/cmake.tar.gz
RUN mkdir /opt/cmake && tar -xzf /src/cmake.tar.gz -C /opt/cmake --strip-components=1
ENV PATH=/opt/gcc/bin:/opt/cmake/bin:/opt/qt/bin:/usr/sbin:/usr/bin:/sbin:/bin CC=/opt/gcc/bin/gcc CXX=/opt/gcc/bin/g++

# Qt 6.12.1 with the security patches published after it; drop them with
# 6.12.2. Left out: everything the app does not use.
FROM toolchain AS qt
ADD --checksum=sha256:cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53 \
    https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qtbase-everywhere-src-6.12.1.tar.xz /src/qtbase.tar.xz
ADD --checksum=sha256:6a7157a9a0556a129ae6582c7fbe57a0d6c0b83083cfcbd38d5d4a93b30c46e1 \
    https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qtsvg-everywhere-src-6.12.1.tar.xz /src/qtsvg.tar.xz
ADD --checksum=sha256:226cafcfd3b8c009f178d157d0772f902f6ee693ee39d219aba50eef0473c143 \
    https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/qtwayland-everywhere-src-6.12.1.tar.xz /src/qtwayland.tar.xz
ADD --checksum=sha256:812f1e21def071abf5289fb6a117c055bafcbece00c1b7a16426d5a32cae1e40 \
    https://download.qt.io/official_releases/qt/6.12/CVE-2026-124650-qtbase-6.12.diff /src/patches/1.diff
ADD --checksum=sha256:a3218e14cf7774af1f34eb91a4e12784a39d9f2071944c3a79d46920e0382ea1 \
    https://download.qt.io/official_releases/qt/6.12/CVE-2026-124632-qtbase-6.12.zip /src/patches/2.zip
ADD --checksum=sha256:0e8ed0640ebe206ccf34a28a2945c64d6e81b8b2af6ef889df908fed4b80ea33 \
    https://download.qt.io/official_releases/qt/6.12/CVE-2026-134946-qtbase-6.12-0001.diff /src/patches/3.diff
ADD --checksum=sha256:a15984e72363a52334c0c15965e61dc7bc1c33e53a752b2365cdef247b62caf8 \
    https://download.qt.io/official_releases/qt/6.12/CVE-2026-134946-qtbase-6.12-0002.diff /src/patches/4.diff
ARG JOBS=6
RUN set -e; cd /src; for m in qtbase qtsvg qtwayland; do mkdir $m; tar -xJf $m.tar.xz -C $m --strip-components=1; done; \
    unzip -q patches/2.zip -d patches/2; cd qtbase; \
    for p in ../patches/1.diff ../patches/2/*-0001.diff ../patches/2/*-0002.diff ../patches/3.diff ../patches/4.diff; do \
      patch -p1 --forward --batch < "$p"; done
RUN mkdir /src/b && cd /src/b && ../qtbase/configure -prefix /opt/qt -release -opensource -confirm-license \
      -nomake examples -nomake tests -no-pch \
      -no-glib -no-icu -no-opengl -no-cups -no-libproxy \
      -no-feature-brotli -no-feature-gssapi -no-feature-zstd -no-feature-sql -no-feature-printsupport \
      -no-feature-androiddeployqt -no-feature-vulkan \
      -system-zlib -system-freetype -system-harfbuzz -system-libpng -system-pcre -system-doubleconversion \
      -fontconfig -xcb -xcb-xlib -dbus-linked -openssl-runtime \
 && cmake --build . --parallel "$JOBS" && cmake --install .
RUN for m in qtsvg qtwayland; do mkdir /src/b-$m && cd /src/b-$m && qt-configure-module ../$m \
      && cmake --build . --parallel "$JOBS" && cmake --install . || exit 1; done

# The notices of the third-party code inside Qt: every qt_attribution.json and
# the licence and copyright files it names, in the source tree's layout.
RUN <<'EOF'
python3 - <<'PY'
import json, pathlib, shutil
src, out = pathlib.Path("/src"), pathlib.Path("/src/licences")
for module in ("qtbase", "qtsvg", "qtwayland"):
    files = set((src / module / "LICENSES").iterdir())
    for att in (src / module / "src").rglob("qt_attribution.json"):
        files.add(att)
        data = json.loads(att.read_text(encoding="utf-8"), strict=False)
        for entry in data if isinstance(data, list) else [data]:
            names = entry.get("LicenseFiles", []) + [entry.get(k) for k in ("LicenseFile", "CopyrightFile")]
            for name in filter(None, names):
                files.add((att.parent / entry.get("Path", "") / name).resolve()
                          if (att.parent / entry.get("Path", "") / name).is_file()
                          else (att.parent / name).resolve(strict=True))
    for f in files:
        dest = out / f.relative_to(src)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(f, dest)
PY
EOF

# Built without cache on every release (--no-cache-filter), so the bundled
# Ubuntu libraries carry the day's security updates.
FROM toolchain AS release
RUN apt-get update && apt-get upgrade -y
COPY --from=qt /opt/qt /opt/qt
COPY --from=qt /src/patches /opt/qt/patches
COPY --from=qt /src/licences /opt/qt/licences
# linuxdeploy-plugin-qt lists this folder; a Qt without OpenGL has none.
RUN mkdir -p /opt/qt/plugins/wayland-graphics-integration-client && chmod -R a+rX /opt/qt/patches /opt/qt/licences

# A plain Ubuntu 26.04 with what every desktop has: the finished AppImage must
# start here, without anything from the build image.
FROM base AS clean
RUN apt-get update && apt-get install -y --no-install-recommends \
      libfontconfig1 libfreetype6 libharfbuzz0b libx11-6 libx11-xcb1 libxcb1 \
      libwayland-client0 libwayland-cursor0 libwayland-egl1 libdbus-1-3 \
      libssl3t64 ca-certificates file binutils

FROM release
