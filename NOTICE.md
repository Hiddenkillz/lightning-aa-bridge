# Third-party components

The bridge software is released under the GNU GPL v3 (see `LICENSE`, and `LICENSE.md` for which license covers which directory). It builds against, links or embeds the components below. Nothing in this repository is a binary image; see "Images" at the end.

## In this repository

| Component | Where | Use | License |
|---|---|---|---|
| Lato Regular / Bold 2.007 (Łukasz Dziedzic) | `assets/Lato-*.ttf`, embedded unmodified in `src/ui/FontData.cpp` | on-screen text | SIL Open Font License 1.1, Reserved Font Name "Lato" (`assets/Lato-OFL.txt`) |
| Material Design Icons (Google), Rounded | `assets/icons/*.svg`, rasterized into `src/ui/IconData.cpp` | UI icons | Apache 2.0 |
| stb_image v2.30 (Sean Barrett) | `src/ui/third_party/stb_image.h` | placeholder art decode | public domain or MIT (your choice) |
| stb_truetype v1.26 (Sean Barrett) | `src/ui/third_party/stb_truetype.h` | font rasterizer | public domain or MIT (your choice) |
| Android Auto logo | inside `assets/placeholders/android-auto-connecting.*` and its embedded copy in `src/ui/PlaceholderData.cpp` | "Android Auto is connecting" placeholder art | Trademark of Google LLC, used only to identify the missing Android Auto picture. Not licensed under this project's licenses. |
| Linux `btusb` patch | `buildroot/board/aabridge/patches/linux/` | wideband speech on ATS2851 Bluetooth dongles | GPL 2.0 only (it is a change to the Linux kernel) |

The rest of `assets/placeholders/` (the camera art and the layout around the logo) is this project's own work, under the GPL v3.

## Built against or linked

| Component | Use | License |
|---|---|---|
| [aasdk](https://github.com/opencardev/aasdk) (opencardev fork; the commit is pinned in `buildroot/package/aasdk/aasdk.mk`) and its Android Auto protobuf definitions | AA protocol on both sides | GPL v3 |
| GStreamer (core, base, good, bad, ugly plugins, gst-libav) | video pipeline | LGPL 2.1 or later (some plugins GPL, see below) |
| GLib / GIO | D-Bus, main loop | LGPL 2.1 or later |
| libusb | USB | LGPL 2.1 or later |
| BlueZ: `libbluetooth` (linked) and `bluetoothd` (over D-Bus) | Bluetooth | GPL 2.0 or later |
| OpenSSL | TLS inside the AA session | Apache 2.0 |
| Protocol Buffers | AA messages | BSD 3-clause |
| Boost | aasdk dependency | Boost Software License 1.0 |

Prior art, with thanks: the Bluetooth bootstrap and the call-audio design follow the public description in [aa-proxy-rs](https://github.com/aa-proxy/aa-proxy-rs) (MIT); the code here is our own. The OBD-II request table follows public community PID documentation (pelican.clutch.engineering).

## In the Buildroot image

The Buildroot tree (`buildroot/`) builds a complete image. The image contains, among others: the Linux kernel (Raspberry Pi tree, GPL 2.0), BusyBox (GPL 2.0), glibc (LGPL 2.1+), systemd (LGPL 2.1+), Buildroot's own scripts (GPL 2.0+), swupdate (GPL 2.0), hostapd and wpa_supplicant (BSD 3-clause), dnsmasq (GPL 2.0/3.0), x264 (GPL 2.0+), OpenH264 (BSD 2-clause, built from source), FFmpeg through gst-libav (LGPL 2.1+, GPL parts where enabled), libjpeg-turbo (IJG / BSD 3-clause / zlib), and firmware: Raspberry Pi boot firmware (Broadcom, redistributable binary license) and linux-firmware Wi-Fi / Bluetooth blobs (various vendor licenses). Buildroot fetches all of these at build time; none of them is in this repository.

**Images are not distributed.** This project publishes source only, not `sdcard.img` or `.swu` files. If you build an image and give it to someone, you take on the obligations that come with it: the GPL source offer for the kernel, BusyBox, x264 and the rest (Buildroot's `make legal-info` collects the sources and license texts), the firmware licenses, and H.264 patent licensing for the encoders (Cisco's OpenH264 patent coverage applies only to binaries Cisco distributes).

Not included, on purpose: Android Auto device certificates and head-unit keys (see `README.md`), recorded phone data, and vendor Bluetooth patch files (`.hcd`). The Buildroot image takes Wi-Fi and Bluetooth firmware from linux-firmware; a Pi OS install takes it from the distribution's packages.

Contributors: busterb ([PR #1](https://github.com/Hiddenkillz/lightning-aa-bridge/pull/1)): the hardware H.264 encoder path and its findings (credited in the source comments).
