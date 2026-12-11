# Building and installing

Read the first section of `README.md` first: without an Android Auto **device** certificate the truck-facing half will not start. This document assumes you understand that and still want to build, read, or port the code.

There are two ways to build:

1. **Buildroot image** (what the author runs since v0.65): a complete SD-card image with a read-only squashfs root, A/B slots and signed over-the-air updates. The Buildroot tree is in `buildroot/`.
2. **Raspberry Pi OS** (the original path): build the binary on or for Pi OS (Bookworm, 64-bit) and copy it onto a Pi OS card.

Either way you need the hardware from `README.md`: a Raspberry Pi 4, a USB-C cable to the vehicle's Android Auto port (it powers the Pi), a UVC camera, two USB Bluetooth adapters, and optionally a vLinker FS for OBD-II.

## Buildroot image

### Build
`buildroot/` is a Buildroot *external tree*. Check out a current Buildroot release next to this repository, then:
```
cd buildroot-src                      # your Buildroot checkout
make BR2_EXTERNAL=/path/to/lightning-aa-bridge/buildroot aabridge_rpi4_defconfig
make menuconfig                       # optional: e.g. System configuration > Root password
AAB_SWU_KEY=/path/to/swupdate-priv.pem AAB_SWU_PUB=/path/to/swupdate-pub.pem make
```
The defconfig pins the Raspberry Pi kernel and pulls in aasdk (`buildroot/package/aasdk`), the bridge itself (`buildroot/package/aa-bridge`), GStreamer, BlueZ, hostapd, dnsmasq and swupdate. A full build takes a while the first time.

Results in `output/images/`:
- `sdcard.img`: the whole card (autoboot, boot A/B, root A/B, data partition).
- `aa-bridge-<version>.swu` and the `aa-bridge-latest.swu` link: the update bundle for the other slot. The version is the build tag `buildroot-YYYYMMDD` (`AAB_BUILD_TAG=...` overrides it).

Notes:
- **Root password.** With the default empty `BR2_TARGET_GENERIC_ROOT_PASSWD`, `post-build.sh` locks the root account and turns off console logins. Set a password in menuconfig if you want console access. SSH is not started.
- **Bench-only option.** `BR2_PACKAGE_AA_BRIDGE_DEBUG_SENSORS` (CMake: `-DAA_BRIDGE_DEBUG_SENSORS=ON`) compiles in simulated vehicle sensor values on the Debug page, for testing on a bench without a vehicle. It is off in the defconfig. Never enable it in a build that goes in a vehicle.
- **Kernel patch.** `buildroot/board/aabridge/patches/linux/` carries a small btusb patch (wideband speech on ATS2851 dongles), applied automatically.

### Signing keys
Updates are RSA-signed. Make a key pair once and keep the private half off the Pi:
```
openssl genrsa -out swupdate-priv.pem 4096
openssl rsa -in swupdate-priv.pem -pubout -out swupdate-pub.pem
```
`AAB_SWU_PUB` is baked into the image as `/etc/swupdate/public.pem`; `AAB_SWU_KEY` signs the bundle. Without them the build still finishes, but the bundle is unsigned and the image has no public key, so its updater refuses every bundle.

Instead of passing them on every `make`, you can put them in `buildroot/local.env` (git-ignored; a shell fragment that `post-build.sh` and `post-image.sh` read, the environment wins):
```
AAB_SWU_PUB=${AAB_SWU_PUB:-/path/to/swupdate-pub.pem}
AAB_SWU_KEY=${AAB_SWU_KEY:-/path/to/swupdate-priv.pem}
```

### Your own values: a second overlay
Keep everything that is yours (your defaults, extra scripts, keys) out of this tree, so you can follow `dev` or `main` without merging. Buildroot takes several rootfs overlays and several external trees, so add your own next to this one:
- **A second rootfs overlay.** In menuconfig, *System configuration > Root filesystem overlay directories* takes a space-separated list: keep `$(BR2_EXTERNAL_AA_BRIDGE_PATH)/board/aabridge/rootfs_overlay` and add a directory of your own after it. Two files in it have a meaning to the bridge:
  - `/usr/share/aa-bridge/defaults.conf`: image defaults in `aa-bridge.conf` syntax (`key=value`). They are read first; the card's `/etc/aa-bridge/aa-bridge.conf` overrides them. Use it for values you want in every card you flash, e.g. `hu_year=` for your vehicle's model year (the code's default is 2024).
  - `/usr/local/bin/aa-bridge-local.sh` (executable): an optional hook. `aa-bridge.service` starts it in the background after the bridge, with its output in `/var/log/aa-bridge.log`. Use it to start your own extras; the bridge never depends on it.
- **A second `BR2_EXTERNAL` tree** (`make BR2_EXTERNAL=/path/to/lightning-aa-bridge/buildroot:/path/to/yours ...`) for your own packages or a defconfig of your own.
- **`buildroot/local.env`** for the signing key paths (see above).

Your private settings then live in a small repository of your own, and your image is this tree plus that overlay.

### Flash
```
tools/flash-image.sh output/images/sdcard.img /dev/sdX --md-cert-dir DIR --hu-dir DIR \
    [--conf aa-bridge.conf] [--set key=value ...] [--prefs prefs.conf] [--update-url URL]
```
It writes the image to a USB card reader (it refuses any device that is not USB), grows the data partition to the end of the card and seeds it: the configuration (`/etc/aa-bridge/aa-bridge.conf`), the certificates, the optional UI preferences and the update URL. `--md-cert-dir` holds `md_cert.pem` + `md_key.pem` (the device certificate, see `README.md`); `--hu-dir` holds `hu_cert.pem` + `hu_key.pem` (the head-unit identity toward the phone). Read the script before running it; it is short. Set your own `ap_password` with `--set`.

### Over-the-air updates
The updater reads `/etc/aa-bridge/update.conf` on the data partition:
```
url=http://your-server:8000/aa-bridge-latest.swu
```
Serve `aa-bridge-latest.swu` and a text file `aa-bridge-latest.version` (the version string, e.g. `buildroot-20250101`) from the same directory. When the Pi has a network connection, a timer checks the version file. If it names a build newer than the running one (and than an update already waiting), the Pi downloads the bundle (resuming after a power cut) and checks its signature. The version that counts is the one inside the signed bundle (`version` in its `sw-description`, which `post-image.sh` fills with the build tag): it must equal the version file, otherwise the bundle is discarded. Only then is it installed into the inactive slot. Nothing restarts: the Debug page then offers "Restart into <version>". A build that fails to come up falls back to the previous slot. Getting the Pi onto a network for updates is up to you. Its Wi-Fi radio already runs the phone's access point, and a station on the same radio has to use the same channel (`ap_channel`).

### Home network link (not included)
The Settings "Home Wi-Fi" chip, the Connections "Home network" row and the Experimental "Home Wi-Fi link while driving" toggle report on an optional station that joins your own network while parked (for updates). The station script is not part of this release: without one, those rows simply show "Not connected". If you write your own, it brings up a second interface on the AP's channel (the radio cannot do two channels at once), writes the station's address to `/run/aab-home`, and must remove the station when `/run/aab-moving` exists.

## Raspberry Pi OS

### What you need
- Raspberry Pi 4 running Raspberry Pi OS (Bookworm, 64-bit). Kernel 6.6 is what the author ran.
- Packages: `cmake g++ pkg-config libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libssl-dev libprotobuf-dev protobuf-compiler libboost-all-dev libbluetooth-dev libglib2.0-dev libusb-1.0-0-dev`
- [aasdk](https://github.com/opencardev/aasdk) (the opencardev fork; `buildroot/package/aasdk/aasdk.mk` names the exact commit) built and installed on the Pi or in your cross sysroot. `CMakeLists.txt` finds it with `find_package(aasdk)`.

### Build
```
mkdir build && cd build
cmake .. && make -j4
```
To cross-build on an x86 host against a copied Pi OS root filesystem, use `-DCMAKE_TOOLCHAIN_FILE=../aarch64-sysroot.cmake -DSYSROOT=/path/to/rootfs`. The author runs the test suite under `qemu-aarch64-static`. `tools/regress.sh` is that suite; it takes its paths from `AAB_BUILD_DIR`, `AAB_SYSROOT`, `AAB_HU_CERT_DIR` and `AAB_MD_CERT_DIR`. Every test that touches the AA protocol takes certificate paths, which is why you cannot run the full suite without the certificates. The UI and protocol-free tests build on any Linux PC with g++; the command line is in each test's first lines (for example `tests/menu_test.cpp`).

### Install on a card
`tools/deploy-card.sh <binary> --scripts --md-cert-dir <dir with md_cert.pem + md_key.pem> [--set key=value ...]` copies the binary, scripts, systemd units and config onto an already-imaged **Pi OS** card in a USB reader on this host. It does not work on a Buildroot card (different partition layout). Read the script; it is short and every option is commented. Configuration keys and defaults are in `src/Config.h`.

## Screenshots
`tools/gen-screenshots.sh` renders `docs/screenshots/` from the UI code on a PC (g++ and Python with Pillow).

## Layout
- `src/headunit/` the head-unit role (phone side): Wi-Fi AP, Bluetooth bootstrap, AA session with the phone
- `src/device/` the phone role (vehicle side): USB gadget, AA session with the head unit, sensor/audio relays
- `src/compositor/` GStreamer pipeline: decode, camera, overlay, encode
- `src/ui/` the on-screen UI: layout, menu, rasterizer, touch routing
- `src/btcall/` the hands-free call bridge between the two Bluetooth radios
- `src/obd/` OBD-II poller and the Lightning request table
- `tests/` one program per subsystem, run by `tools/regress.sh`
- `buildroot/` the Buildroot external tree: defconfig, board files (A/B layout, post-build/post-image, swupdate), packages for aasdk and the bridge
- `config/` a sample `aa-bridge.conf`
