#!/usr/bin/env bash
# Install TuxClicker from a release bundle or from a source checkout.
set -euo pipefail

source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
prefix="$HOME/.local"
custom_prefix=false
install_deps=false
install_udev=false
uninstall=false

usage() {
    cat <<'HELP'
Usage: ./install.sh [--deps] [--udev] [--prefix DIRECTORY] [--uninstall]

Installs TuxClicker for the current user, including the desktop launcher and icon.

  --deps       Install required packages using the distribution's package manager.
  --udev       Install the Rapoo USB access rule (requires sudo).
  --prefix     Change the destination prefix (default: ~/.local).
  --uninstall  Remove the executable and desktop integration. Settings are kept.
               Combine with --udev to remove an unchanged rule installed by this script.
  --help       Show this help.
HELP
}

die() {
    printf 'TuxClicker: %s\n' "$*" >&2
    exit 1
}

while (($#)); do
    case "$1" in
        --deps) install_deps=true ;;
        --udev) install_udev=true ;;
        --uninstall) uninstall=true ;;
        --prefix)
            (($# >= 2)) || die "--prefix requires a directory."
            prefix="$2"
            custom_prefix=true
            shift
            ;;
        --help|-h) usage; exit 0 ;;
        *) die "Unknown option: $1" ;;
    esac
    shift
done

[[ "$(uname -s)" == Linux ]] || die "This installer supports Linux."
[[ $EUID -ne 0 ]] || die "Run this installer as your normal user. The --udev and --deps options request sudo as needed."
[[ -n "$prefix" ]] || die "The prefix cannot be empty."

mkdir -p -- "$prefix"
prefix="$(cd -- "$prefix" && pwd)"
bin_dir="$prefix/bin"
data_dir="$prefix/share"
if ! $custom_prefix; then
    data_dir="${XDG_DATA_HOME:-$data_dir}"
fi
desktop_dir="$data_dir/applications"
icon_dir="$data_dir/icons/hicolor/128x128/apps"
rule="$source_dir/packaging/70-tuxclicker.rules"
installed_rule=/etc/udev/rules.d/70-tuxclicker.rules

reload_udev() {
    if command -v udevadm >/dev/null 2>&1; then
        sudo udevadm control --reload-rules
    fi
}

if $uninstall; then
    rm -f -- "$bin_dir/tuxclicker" "$desktop_dir/tuxclicker.desktop" "$icon_dir/tuxclicker.png"
    if $install_udev && [[ -f "$installed_rule" ]]; then
        if [[ -r "$rule" ]] && cmp -s -- "$rule" "$installed_rule"; then
            sudo rm -- "$installed_rule"
            reload_udev
        else
            printf 'The system udev rule differs from this release and was kept.\n'
        fi
    fi
    printf 'TuxClicker removed. Your profiles and preferences have been kept.\n'
    exit 0
fi

bundle=false
if [[ -x "$source_dir/bin/tuxclicker" && -f "$source_dir/share/applications/tuxclicker.desktop" ]]; then
    bundle=true
elif [[ ! -f "$source_dir/CMakeLists.txt" ]]; then
    die "Run this script from an extracted release or the TuxClicker source directory."
fi

if $install_deps; then
    ID= ID_LIKE=
    # Distribution-provided os-release is the standard detection mechanism.
    . /etc/os-release
    case " $ID ${ID_LIKE:-} " in
        *" arch "*|*" cachyos "*)
            packages=(qt6-base qt6-wayland hidapi ca-certificates)
            if ! $bundle; then packages+=(cmake gcc pkgconf); fi
            sudo pacman -S --needed "${packages[@]}"
            ;;
        *" debian "*|*" ubuntu "*)
            packages=(qt6-qpa-plugins qt6-wayland libhidapi-hidraw0 ca-certificates)
            for library in libqt6widgets6 libqt6concurrent6 libqt6network6; do
                if apt-cache show "${library}t64" >/dev/null 2>&1; then
                    packages+=("${library}t64")
                else
                    packages+=("$library")
                fi
            done
            if ! $bundle; then packages+=(build-essential cmake qt6-base-dev libhidapi-dev pkg-config); fi
            sudo apt-get update
            sudo apt-get install "${packages[@]}"
            ;;
        *" fedora "*|*" rhel "*)
            packages=(qt6-qtbase qt6-qtwayland hidapi ca-certificates)
            if ! $bundle; then packages+=(gcc-c++ cmake qt6-qtbase-devel hidapi-devel pkgconf-pkg-config); fi
            sudo dnf install "${packages[@]}"
            ;;
        *)
            die "Automatic dependency installation is unavailable for this distribution. Install Qt 6.4+ Widgets/Network/Concurrent and HIDAPI using your package manager."
            ;;
    esac
fi

if $bundle; then
    binary="$source_dir/bin/tuxclicker"
    desktop="$source_dir/share/applications/tuxclicker.desktop"
    icon="$source_dir/share/icons/hicolor/128x128/apps/tuxclicker.png"
else
    command -v cmake >/dev/null || die "CMake is required to build from source. Run ./install.sh --deps or download a release."
    build_dir="$source_dir/build-install"
    printf 'Building TuxClicker from source…\n'
    cmake -S "$source_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
    cmake --build "$build_dir" --parallel
    binary="$build_dir/tuxclicker"
    desktop="$source_dir/packaging/tuxclicker.desktop"
    icon="$source_dir/assets/tuxclicker-tray.png"
fi

# Detect missing/incompatible shared libraries before copying the application.
if command -v ldd >/dev/null 2>&1; then
    if ! libraries="$(LC_ALL=C ldd "$binary" 2>&1)" ||
       grep -qE 'not found|not a dynamic executable' <<<"$libraries"; then
        printf '%s\n' "$libraries" >&2
        die "The executable requires compatible runtime libraries. Try --deps or the native package for your distribution."
    fi
fi

mkdir -p -- "$bin_dir" "$desktop_dir" "$icon_dir"
# Replace the executable atomically, including when a previous version is running.
temp_binary="$(mktemp "$bin_dir/.tuxclicker.XXXXXX")"
trap 'rm -f -- "$temp_binary"' EXIT
install -m 755 -- "$binary" "$temp_binary"
mv -f -- "$temp_binary" "$bin_dir/tuxclicker"

# The desktop session may not include ~/.local/bin in PATH. Use the absolute
# executable path with the escaping specified by the desktop entry standard.
exec_path="$bin_dir/tuxclicker"
exec_path="${exec_path//\\/\\\\}"
exec_path="${exec_path//\"/\\\"}"
exec_path="${exec_path//\$/\\\$}"
exec_path="${exec_path//\`/\\\`}"
exec_path="${exec_path//%/%%}"
while IFS= read -r line || [[ -n "$line" ]]; do
    if [[ "$line" == Exec=* ]]; then
        printf 'Exec="%s"\n' "$exec_path"
    else
        printf '%s\n' "$line"
    fi
done < "$desktop" > "$desktop_dir/tuxclicker.desktop"
chmod 644 "$desktop_dir/tuxclicker.desktop"
install -m 644 -- "$icon" "$icon_dir/tuxclicker.png"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$desktop_dir" >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -f -t "$data_dir/icons/hicolor" >/dev/null 2>&1 || true
fi

if $install_udev; then
    [[ -r "$rule" ]] || die "The USB access rule is missing."
    sudo install -m 644 -- "$rule" "$installed_rule"
    reload_udev
    printf 'Reconnect your Rapoo mouse or receiver to apply the new USB permissions.\n'
fi

printf '\nTuxClicker installed. Open it from your application menu, or run:\n  %s\n' "$bin_dir/tuxclicker"
if ! $install_udev; then
    printf 'If the mouse cannot be opened, run ./install.sh --udev and reconnect it.\n'
fi
