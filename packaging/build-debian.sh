#!/usr/bin/env bash
# Runs in the disposable Debian bookworm build container.
set -euo pipefail
: "${VERSION:?}" "${RELEASE_UID:?}" "${RELEASE_GID:?}"

export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends build-essential cmake qt6-base-dev libhidapi-dev pkg-config dpkg-dev fakeroot ca-certificates

cmake -S /source -B /work/build -DCMAKE_BUILD_TYPE=Release
cmake --build /work/build --parallel "${BUILD_JOBS:-4}"
ctest --test-dir /work/build --output-on-failure

cd /work
package=/work/debian/tuxclicker
mkdir -p "$package/DEBIAN"
DESTDIR="$package" cmake --install /work/build --prefix /usr --strip
install -Dm644 /source/packaging/70-tuxclicker.rules "$package/usr/lib/udev/rules.d/70-tuxclicker.rules"
install -Dm644 /source/LICENSE "$package/usr/share/doc/tuxclicker/copyright"
install -Dm644 /source/README.md "$package/usr/share/doc/tuxclicker/README.md"

# dpkg-shlibdeps derives minimum compatible library versions from the actual ELF.
cat > /work/debian/control <<'CONTROL'
Source: tuxclicker
Section: utils
Priority: optional
Maintainer: TuxClicker contributors <noreply@github.com>
Standards-Version: 4.6.2

Package: tuxclicker
Architecture: any
Description: Native mouse configuration manager
CONTROL
dependencies="$(dpkg-shlibdeps -O "$package/usr/bin/tuxclicker" | sed -n 's/^shlibs:Depends=//p')"
[[ -n "$dependencies" ]]
architecture="$(dpkg --print-architecture)"
cat > "$package/DEBIAN/control" <<CONTROL
Package: tuxclicker
Version: $VERSION
Section: utils
Priority: optional
Architecture: $architecture
Maintainer: TuxClicker contributors <noreply@github.com>
Depends: $dependencies, qt6-qpa-plugins, qt6-wayland
Recommends: ca-certificates, qt6-image-formats-plugins
Homepage: https://github.com/lunarafael/TuxClicker
Description: Native mouse configuration manager
 Configure DPI, polling rate, button assignments and profiles on supported
 Rapoo mice using a lightweight Qt desktop application.
CONTROL

# Reload the installed, narrowly scoped access rule. Reconnecting the device
# applies it without disturbing other connected USB input devices.
cat > "$package/DEBIAN/postinst" <<'POSTINST'
#!/bin/sh
set -e
if [ "$1" = configure ] && command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules >/dev/null 2>&1 || true
fi
exit 0
POSTINST
cat > "$package/DEBIAN/postrm" <<'POSTRM'
#!/bin/sh
set -e
if [ "$1" = remove ] && command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules >/dev/null 2>&1 || true
fi
exit 0
POSTRM
chmod 0755 "$package/DEBIAN/postinst" "$package/DEBIAN/postrm"
deb="/out/tuxclicker_${VERSION}_${architecture}.deb"
dpkg-deb --root-owner-group --build "$package" "$deb"

# Portable bundle uses the same Debian-built executable (glibc 2.36 baseline)
# and the user's native Qt/HIDAPI runtime libraries, rather than bundling Qt.
case "$architecture" in
    amd64) machine=x86_64 ;;
    arm64) machine=aarch64 ;;
    *) machine="$architecture" ;;
esac
name="TuxClicker-${VERSION}-linux-${machine}"
portable="/work/$name"
cmake --install /work/build --prefix "$portable" --strip
install -m755 /source/install.sh "$portable/install.sh"
install -m644 /source/README.md /source/LICENSE "$portable/"
install -Dm644 /source/packaging/70-tuxclicker.rules "$portable/packaging/70-tuxclicker.rules"
archive="/out/$name.tar.gz"
tar -czf "$archive" --owner=0 --group=0 -C /work "$name"
chown "$RELEASE_UID:$RELEASE_GID" "$deb" "$archive"

# Check the release executable without requiring a display or a mouse.
QT_QPA_PLATFORM=offscreen "$portable/bin/tuxclicker" --version
dpkg-deb --info "$deb"
