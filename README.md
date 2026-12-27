<p align="center">
  <img src="assets/tuxclicker-tray.png" alt="TuxClicker logo" width="120" />
</p>

<h1 align="center">TuxClicker</h1>

A lightweight native mouse configuration manager for Linux, inspired by
[ClickSync](https://github.com/Nuitfanee/ClickSync). Built with C++17, Qt 6 Widgets
and HIDAPI.

## Features

- English desktop interface with a device sidebar, DPI, button binding,
  advanced settings and polling-rate pages.
- Dark, light and custom themes with color presets, an RGB/hex editor, and optional transitions.
- Hardware configuration of up to six DPI stages with a slider and editable sensitivity,
  polling rate, performance mode, Motion Sync, Angle Snapping, Ripple Control,
  lift-off distance, sensor angle, button scanning, debounce, sleep and
  additional Rapoo firmware options.
- Single-action hardware button remapping through a categorized picker with foreground key capture, keyboard keys, media actions and device functions. The primary click is protected, and button hover shows its position on the product image.
- Device-specific onboard profiles, local backups, and profile switching via the tray or a physical mouse button. Optional desktop notifications and battery-colored tray icons.
- Close to tray, reopen the window or quit from the tray menu.
- Per-device custom names and image sources from the repository, the web, or local files, with an option to hide the image.
- A standalone demo that never opens or configures a real mouse.

## Compatibility

The first backend implements the Rapoo second-generation 54L15/3950 protocol
documented by ClickSync. Readback was verified on the connected Rapoo VT7 MAX receiver
`24AE:1416`. The official driver manifest identifies this model, and the device
reported two existing onboard configurations. Available settings depend on
firmware responses. The current profile is read from the hardware rather than
assuming slot zero. The firmware offers up to eight named profile slots.
The bottom DIY button and DPI +/− are detected separately.

Battery and connection status come from the manufacturer-specific status reports
and connection register. TuxClicker keeps an event-driven listener on the
matched configuration interface for battery and profile updates. An unknown
battery level is displayed until the mouse sends a valid status report.

The **Profiles** page can create an onboard copy, select an existing profile, or
assign the same profile-cycle button in every occupied slot. Named non-default slots can be deleted with confirmation; slot zero is protected. Local backups
from earlier versions remain available. Apply backup snapshots explicitly to
the active onboard profile.

Advanced settings can be restored to TuxClicker's conservative defaults using
**Reset to defaults**, then saved with **Apply changes**. This does not invoke
the manufacturer's whole-device factory reset.

The polling-rate page shows a relative power-demand estimate. The VT7 MAX uses
Rapoo's published [battery-life references](https://shop.rapoo.com/products/rapoo-vt7-max-gen2-wireless-gaming-mouse-53g-ultra-lightweight)
at 1000/2000/4000/8000 Hz, with a qualitative sensor-mode contribution.
These estimates are separate from the battery percentage reported by the device.

Notifications use confirmed configuration changes and the vendor's passive
status reports. The tray icon can optionally show green, yellow, or red at
battery thresholds above 50%, 21–50%, and 20% or lower. An unknown charge level
keeps the normal application icon.

| Normal | Above 50% | 21–50% | 20% or lower |
| :---: | :---: | :---: | :---: |
| <img src="assets/tuxclicker-tray.png" alt="Normal" width="48" /> | <img src="assets/tuxgoodbat.png" alt="Good battery" width="48" /> | <img src="assets/tuxmediumbat.png" alt="Medium battery" width="48" /> | <img src="assets/tuxlowbat.png" alt="Low battery" width="48" /> |

The device backend interface and registry provide an extension point for
additional brands. Razer, Logitech, ATK and Ninjutso require their own protocol
adapters. Windows transport and tray support can be developed using Qt/HIDAPI,
but the current Rapoo transport and permission handling are validated on
Linux only.

## Install

Download the package for your Linux distribution from the
[GitHub Releases](https://github.com/lunarafael/TuxClicker/releases) page.
The following commands use version 0.1.0 as an example.

### Arch Linux / CachyOS

```sh
sudo pacman -U ./tuxclicker-0.1.0-1-x86_64.pkg.tar.zst
```

### Debian / Ubuntu

```sh
sudo apt install ./tuxclicker_0.1.0_amd64.deb
```

Both native packages install the executable, menu entry, icon, and the scoped
Rapoo USB access rule. Reconnect the mouse or receiver after installation, then
open **TuxClicker** from your application menu. The application runs as your
normal user. Remove it with `sudo pacman -R tuxclicker` or
`sudo apt remove tuxclicker`, respectively.

### Other Linux distributions / user-local installation

Extract `TuxClicker-0.1.0-linux-x86_64.tar.gz`, then run:

```sh
cd TuxClicker-0.1.0-linux-x86_64
./install.sh
```

The bundle uses the system's Qt 6.4+ and HIDAPI runtime libraries. It is built on
Debian 12 (glibc 2.36). If dependencies or USB access are missing:

```sh
./install.sh --deps --udev
```

`--deps` installs dependencies on Arch-based, Debian/Ubuntu-based, and
Fedora-based distributions. `--udev` installs the matching Rapoo permission
rule. These options use sudo, while the application itself and the desktop
launcher are installed under your user account. The same installer also works
from a source checkout, building the executable if needed.

Run `./install.sh --uninstall` to remove the user-local installation; local
profiles and preferences are preserved. Add `--udev` if you also want to
remove the unchanged permission rule installed by this script.

## Build releases

To produce release assets, install Docker and run from the repository root:

```sh
./scripts/build-releases.sh
```

The script builds and tests TuxClicker in Debian 12 and official Arch Linux
containers. The `debian` and `arch` arguments build only that target. It
writes the `.deb`, `.pkg.tar.zst`, portable `.tar.gz`, and SHA-256 checksum
manifest to the git-ignored `builds/` directory. Upload these files as assets
of a GitHub Release. Compilation and all package dependencies are isolated in
the build containers.

## Build and run

Dependencies: CMake, a C++17 compiler, Qt 6.4 or later (Widgets, Concurrent and
Network), and HIDAPI.

Arch Linux / CachyOS:

```sh
sudo pacman -S --needed cmake gcc qt6-base hidapi
```

Debian / Ubuntu:

```sh
sudo apt install build-essential cmake qt6-base-dev libhidapi-dev pkg-config
```

Build and run:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/tuxclicker
```

Preview without hardware:

```sh
./build/tuxclicker --demo
```

Other useful commands:

```sh
./build/tuxclicker --list-devices
./build/tuxclicker --read-device
./build/tuxclicker --minimized
ctest --test-dir build --output-on-failure
```

`--read-device` performs the Rapoo session handshake and reads settings.
It does not change configurable values. The protocol test uses emulated
HID reports and does not access real devices.

### Linux HID permissions

TuxClicker runs as the current user. On systems where access to the Rapoo
configuration interface is already granted, no additional steps are required.
If opening the device fails, install the included udev rule for the
`24AE:1416` USB configuration interface and reconnect the mouse or receiver:

```sh
sudo install -m 644 packaging/70-tuxclicker.rules /etc/udev/rules.d/70-tuxclicker.rules
sudo udevadm control --reload-rules
```

Other Rapoo hardware IDs may require a similarly scoped udev rule for the
appropriate configuration interface.

### Desktop launcher

Install the binary, desktop entry and icon under your user prefix:

```sh
cmake --install build --prefix "$HOME/.local"
```

Ensure `~/.local/bin` is in your desktop session's executable search path.
The tray requires a desktop environment supporting system tray icons.

## Design and resource usage

TuxClicker sends vendor HID reports only to the matched configuration
interface. Settings are applied explicitly, then read back from the hardware.
Profiles are stored in hardware slots with optional local backups. The profile-cycle action runs entirely on the device firmware. The application never implements macro playback, automation,
game process access, global input hooks, or input injection. Compatibility with
a specific game's anti-cheat rules cannot be guaranteed.

The UI uses native Qt Widgets and embedded artwork. HID reads and writes run on
a worker thread. When hidden, a low-frequency device discovery timer and an event-driven vendor status listener remain active. Foreground configuration refreshes and painting stop. The
program does not need elevated privileges, a browser runtime, or a background
service.

## Extending device support

Each brand implements the `Backend` interface in `src/device.h` and registers its
adapter in `src/device.cpp`. Discovery, allowed options, communication and
validation belong to the adapter; the interface works with semantic settings.
DPI limits, stage count and button availability are supplied by each adapter.

## License and credits

GPL-2.0. The Rapoo protocol implementation is based on
[Nuitfanee/ClickSync](https://github.com/Nuitfanee/ClickSync), revision
`3a945428b25bf6b2db0e8750f819666caff9cda5`, licensed under GPL-2.0.
The VT7 MAX and VT3 product images are original manufacturer-supplied
images from the public [Rapoo AHUB](https://hub.rapoo.com/) asset CDN:
[VT7 MAX](https://hwsoft.rapoo.com/webdriver/AHUB_WEB/dist/manifests/VT7%20MAX/func_Black.png)
and [VT3](https://hwsoft.rapoo.com/webdriver/AHUB_WEB/dist/manifests/VT3/func_Black.png).
The image copyrights belong to their respective owners. Onboard-slot addresses,
button identifiers and status-report fields were verified against the Rapoo
AHUB public implementation and device readback.
See [LICENSE](LICENSE).
