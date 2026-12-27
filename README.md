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
- Optional start at login, disabled by default. Enable **Start automatically at login**
  in **Settings → Background** to launch in the system tray.
- Per-device custom names and image sources from the repository, the web, or local files, with an option to hide the image.
- A standalone demo that never opens or configures a real mouse.

## Compatibility

Only the Rapoo VT7 MAX has been checked against physical hardware here. The
other adapters are **experimental** and tested with simulated reports.
Available controls depend on the USB interface and firmware. Local profiles
work across adapters. Button remapping and onboard profile management are
currently specific to Rapoo.

| Mouse or family | Available controls |
| --- | --- |
| Rapoo VT7 MAX, VT3, VT3 MAX and matching 54L15/3950 interfaces | DPI, polling, button binding, sensor settings, onboard profiles |
| Razer Naga X (`1532:0096`) | Up to five stages, 100–18,000 DPI, 125/500/1000 Hz and separate wheel and thumb grid brightness |
| Razer Viper V3 Pro, Viper V4 Pro, DeathAdder V3 Pro and V3 HyperSpeed | DPI stages, polling and battery when reported |
| ATK 54L15/3950 and compatible Compx devices | Up to six DPI stages and polling |
| Ninjutso Sora V3 | Up to four DPI stages, polling and battery when reported |
| CRDRAKO KO-ONE and KO-ONE 8K | Up to five DPI stages, polling and battery when reported |
| Logitech PRO X SUPERLIGHT 2, 2 DEX, 2C, PRO 2 LIGHTSPEED and PRO X2 SUPERSTRIKE | HID++ mode-dependent settings and battery when reported |

The Naga X uses the wired configuration interface. Its 12 side buttons retain
their existing mappings. TuxClicker communicates directly over HID and needs
no additional daemon. Close other mouse configuration utilities before use.
The HyperPolling receiver is recognized separately. The connected mouse and
firmware determine whether it answers the supported commands.

Logitech support checks the device name returned by HID++ before configuration.
In host mode it uses live DPI and report-rate features when exposed. Changes
can be temporary. The Superstrike only exposes live DPI for reading because
[hardware tests](https://github.com/k4z-1337/linux-superstrike/blob/main/REVERSE_ENGINEERING.md)
found that firmware can ignore live DPI changes and return stale values.
In onboard mode TuxClicker can select existing DPI stages and display the
configured report rate for format 6 profiles. It never switches the memory
mode or rewrites Logitech profile sectors.

### Rapoo details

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

Device discovery and permission handling target Linux. Windows and other
brands including SteelSeries and Redragon are outside the current scope.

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
USB access rules. Reconnect the mouse or receiver after installation, then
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
Fedora-based distributions. `--udev` installs the included USB permission
rules. These options use sudo, while the application itself and the desktop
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
./build/tuxclicker --demo          # Rapoo VT7 MAX
./build/tuxclicker --demo-naga-x   # Razer Naga X
```

Other useful commands:

```sh
./build/tuxclicker --list-devices
./build/tuxclicker --read-device
./build/tuxclicker --minimized
ctest --test-dir build --output-on-failure
```

`--read-device` reads the first matched device without changing its settings.
The protocol tests use emulated HID reports and do not access real devices.

### Linux HID permissions

Run TuxClicker as your normal user. If USB access fails, install the rules
below and reconnect the mouse or receiver. These rules cover known Rapoo,
Razer and LIGHTSPEED receiver interfaces, including interface 03 on the Naga X.

```sh
sudo install -m 644 packaging/70-tuxclicker.rules /etc/udev/rules.d/70-tuxclicker.rules
sudo udevadm control --reload-rules
```

ATK, Ninjutso, CRDRAKO and other USB variants may require a local rule if
your desktop does not already grant access. Use `--list-devices` to identify
the matching hidraw node. Inspect its USB product ID and interface number
with `udevadm info --attribute-walk --name=/dev/hidrawN`. Restrict any extra
`uaccess` rule to that product and interface, following the packaged examples.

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

The Rapoo adapter lives in `src/rapoo.cpp`. Additional models use the shared
HID transport, USB matching, limits and validation in `src/usb_mice.cpp`.
Their protocol functions operate on semantic settings through `mouse::Transport`.
Add hardware-independent tests to `tests/usb_protocol.cpp` and only expose
settings confirmed by the protocol. The UI loads the selected mouse image
on demand. The nine additional PNGs in `assets/mice/` total about 253 KiB.

## License and credits

GPL-2.0. Protocol references include
[OpenRazer](https://github.com/openrazer/openrazer/tree/d2ef6275b0a4b8accc30df10993dd0c2ed7f26dd/driver),
[Solaar](https://github.com/pwr-Solaar/Solaar/tree/e7304c4c451cc9bb4f206a914844525e67856a28/lib/logitech_receiver)
and [libratbag](https://github.com/libratbag/libratbag/blob/f77322f9c8fa3d6ef27685628a5bed8080954ac9/src/hidpp20.c).
Device identification and protocol implementations draw on
[Nuitfanee/ClickSync](https://github.com/Nuitfanee/ClickSync), revision
`3a945428b25bf6b2db0e8750f819666caff9cda5`, licensed under GPL-2.0.

The resized product images in `assets/mice/` come from
[ClickSync assets](https://github.com/Nuitfanee/ClickSync/tree/3a945428b25bf6b2db0e8750f819666caff9cda5/assets/images)
(GPW, GPW DEX, GPW Superstrike, Ninjutso and KO-ONE) and Razer
([Naga X](https://dl.razerzone.com/src/3993-1-EN-V2.png),
[Viper V3 Pro](https://dl.razerzone.com/src2/14044/14044-1-en-v1.png),
[Viper V4 Pro](https://dl.razerzone.com/src2/20779/20779-01-en-v1.png)
and [DeathAdder V3](https://dl.razerzone.com/src/6124/6124-1-en-v2.png)).
Some variants share a family image. Unidentified models use a generic icon.

The VT7 MAX and VT3 product images are original manufacturer-supplied
images from the public [Rapoo AHUB](https://hub.rapoo.com/) asset CDN:
[VT7 MAX](https://hwsoft.rapoo.com/webdriver/AHUB_WEB/dist/manifests/VT7%20MAX/func_Black.png)
and [VT3](https://hwsoft.rapoo.com/webdriver/AHUB_WEB/dist/manifests/VT3/func_Black.png).
The image copyrights belong to their respective owners. Onboard-slot addresses,
button identifiers and status-report fields were verified against the Rapoo
AHUB public implementation and device readback.
See [LICENSE](LICENSE).
