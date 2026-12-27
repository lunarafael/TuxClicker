#!/usr/bin/env bash
# Produce distribution packages using disposable Linux build containers.
set -euo pipefail
repo="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
target="${1:-all}"
case "$target" in
    all|debian|arch) ;;
    --help|-h)
        printf 'Usage: %s [all|debian|arch]\n' "$0"
        printf 'Builds .deb, portable .tar.gz and Arch .pkg.tar.zst files in builds/. Requires Docker.\n'
        exit 0 ;;
    *) printf 'Choose all, debian or arch.\n' >&2; exit 1 ;;
esac
command -v docker >/dev/null || { printf 'Docker is required to build releases.\n' >&2; exit 1; }
docker info >/dev/null
if [[ "$target" != debian && "$(uname -m)" != x86_64 ]]; then
    printf 'The Arch release recipe currently targets x86_64. Use the debian target on other supported architectures.\n' >&2
    exit 1
fi
version="$(sed -nE 's/^project\(TuxClicker VERSION ([0-9.]+).*/\1/p' "$repo/CMakeLists.txt")"
[[ -n "$version" ]]
release="$repo/builds"
mkdir -p "$release"
stage="$(mktemp -d "$release/.source.XXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
# Mount only source files needed for compilation, without .git, user settings,
# credentials, previous builds, or host devices.
cp -a -- "$repo/CMakeLists.txt" "$repo/src" "$repo/assets" "$repo/tests" \
    "$repo/packaging" "$repo/install.sh" "$repo/LICENSE" "$repo/README.md" "$stage/"

build() {
    local image="$1" script="$2"
    docker run --rm \
        --mount "type=bind,source=$stage,target=/source,readonly" \
        --mount "type=bind,source=$release,target=/out" \
        --env "VERSION=$version" --env "RELEASE_UID=$(id -u)" --env "RELEASE_GID=$(id -g)" \
        --env "BUILD_JOBS=${BUILD_JOBS:-4}" \
        "$image" bash "/source/packaging/$script"
}

# Native packages are built against their own distribution's system libraries.
if [[ "$target" == all || "$target" == debian ]]; then
    build debian:bookworm-slim build-debian.sh
fi
if [[ "$target" == all || "$target" == arch ]]; then
    build archlinux:base-devel build-arch.sh
fi
(
    cd "$release"
    shopt -s nullglob
    artifacts=(tuxclicker_"${version}"_*.deb tuxclicker-"${version}"-*.pkg.tar.zst TuxClicker-"${version}"-linux-*.tar.gz)
    (("${#artifacts[@]}" > 0))
    sha256sum -- "${artifacts[@]}" > "SHA256SUMS-${version}.txt"
    printf '\nRelease files:\n'
    ls -lh -- "${artifacts[@]}" "SHA256SUMS-${version}.txt"
)
