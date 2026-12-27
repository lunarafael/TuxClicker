#!/usr/bin/env bash
# Runs in the disposable official Arch Linux build container.
set -euo pipefail
: "${VERSION:?}" "${RELEASE_UID:?}" "${RELEASE_GID:?}"

pacman -Syu --noconfirm --needed cmake gcc qt6-base qt6-wayland hidapi pkgconf
useradd -m builder
work=/work/arch
mkdir -p "$work"
cp /source/packaging/PKGBUILD "$work/PKGBUILD"
source_archive="$work/tuxclicker-$VERSION.tar.gz"
tar -czf "$source_archive" --transform="s|^\./|tuxclicker-$VERSION/|" -C /source .
source_hash="$(sha256sum "$source_archive" | cut -d ' ' -f 1)"
chown -R builder:builder "$work"
(
    cd "$work"
    runuser -u builder -- env TUXCLICKER_VERSION="$VERSION" TUXCLICKER_SOURCE_SHA256="$source_hash" \
        BUILD_JOBS="${BUILD_JOBS:-4}" makepkg --nodeps --noconfirm --nosign
)
package="$work/tuxclicker-$VERSION-1-x86_64.pkg.tar.zst"
install -m644 "$package" "/out/$(basename "$package")"
chown "$RELEASE_UID:$RELEASE_GID" "/out/$(basename "$package")"
pacman -Qip "$package"
