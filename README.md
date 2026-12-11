# Lightning AA Bridge

A Raspberry Pi that sits between your phone and the F-150 Lightning's Sync 4 screen. To the phone it is a wireless Android Auto head unit; to the truck it is a phone plugged into the USB port. Because it sees both sides, it can draw things on the Sync screen that neither Android Auto nor Ford offer: a camera window over AA, a live energy page from the truck's own modules, a battery-preconditioning button.

It started as a replacement for an Ottocast adapter that kept failing. It is my daily driver now.

![architecture](docs/architecture.svg)

| | | |
|---|---|---|
| ![Control bar over Android Auto](docs/screenshots/android-auto-bar-1042x1080.png) | ![Camera window over Android Auto](docs/screenshots/window-pip-1042x1080.png) | ![Energy page](docs/screenshots/energy-driving-1042x1080.png) |
| Control bar over Android Auto | Camera window | Energy page |

These are rendered from the UI code on a PC (no phone or camera connected, so the panes show their placeholder art). More, including Settings, Connections, Debug and 720p: [docs/screenshots](docs/screenshots/README.md).

> **Read this before cloning.** The source is here (GPL v3), but you cannot run the vehicle-facing half of it: it needs an Android Auto *device* certificate, the kind a real phone carries, which Google issues and there is no legitimate way for an individual to obtain. Without it, Sync refuses the session. The code is published so it can be read, learned from, and ported, not as a kit. See [About the code](#about-the-code).

## What it does

| Feature | Status |
|---|---|
| Wireless Android Auto, nothing on the phone to install | Works daily |
| Everything AA normally gets from the truck: speed, gear, parking brake, EV battery level and range, night mode, wheel buttons, mic | Works |
| Camera window over Android Auto: drag it, pinch to resize, or go split-screen / full-screen | Works |
| Camera mirror / flip / zoom, drag to choose the visible part, settings persist | Works |
| Phone calls through Sync's own phone UI (caller ID on the cluster, steering-wheel answer/hang-up), phone never paired with Sync | Works; stability under long calls still being proven |
| Battery preconditioning button on the AA screen | Works |
| Energy page: live power (kW), 30-second mi/kWh, pack temperatures, battery health, 12 V battery, preconditioning state, from the truck's modules over OBD-II | **Beta** (first drives now) |
| Energy data as a resizable window next to the camera window | Planned |
| HD voice (wideband calls) | **Experimental** (Settings > Experimental); depends on the Bluetooth dongle |
| Vehicle GPS relayed to the phone, so Android Auto navigates with the truck's GPS (or the phone's own GPS, a setting) | Works |
| Settings > Connections: paired phones, Forget, Reset Bluetooth, Pair a phone (3-minute pairing window) | Works |
| Read-only root (squashfs) with A/B slots: a bad update or a power cut mid-update falls back to the previous slot | Works (Buildroot image) |
| Signed over-the-air updates from a server you run, fetched whenever the Pi has a network connection (mine: home Wi-Fi while parked); installed into the other slot and never restarted into automatically (you tap "Restart into" on the Debug page) | Works (Buildroot image) |

The rule for everything above: **the bridge never disables or hides Android Auto.** It adds things; it does not take anything away or slow anything down noticeably (about one frame of added latency on the video path, hardware-encoded). What Android Auto itself allows while driving is unchanged: the bridge forwards the vehicle's real driving status, speed, gear and parking brake to the phone, and the release build has no way to override them. (A separate build option simulates sensor values for bench testing without a vehicle. It is off by default and is never for a build that goes in a vehicle.)

## How it works, in one paragraph

The Pi runs two Android Auto sessions at once. On the phone side it is a head unit: it brings up a 5 GHz access point, pairs over Bluetooth, and accepts the phone's wireless AA session exactly like an aftermarket wireless adapter does. On the truck side it is a phone: it presents itself on the USB port as an Android device and keeps a wired AA session open with Sync, which gives it the screen, touch input, microphone, and the vehicle's sensor channel. In the middle, the phone's video is decoded, composited with the camera picture and the bridge's own UI, and re-encoded as the "phone's" video for Sync. Touches on the bridge's UI stay in the bridge; everything else is forwarded to the phone untouched. The phone never learns a camera exists.

Calls use the same trick with two USB Bluetooth radios: one is the "car" the phone talks hands-free to, the other is the "phone" Sync talks hands-free to, and call audio is relayed between them. Sync shows its normal call screen; the phone thinks it is in an ordinary car.

Vehicle data beyond what AA provides comes from a USB OBD-II adapter (a vLinker FS) talking to the Lightning's battery, powertrain and body modules with the same requests FORScan and the community Torque/Car Scanner PID lists use. Read-only; the bridge never writes to a module.

## Hardware

Everything is off the shelf. Rough US prices as of late 2026.

| Part | Notes | ~Cost |
|---|---|---|
| Raspberry Pi 4 (4 GB is plenty) | Pi 5 untested | $55 |
| 32 GB+ microSD, decent case with some airflow | runs warm on long drives | $15 |
| USB-C to USB-C cable, short, data-capable | one cable does both: Sync's USB-C port supplies 5 V / 3 A, which powers the Pi, and carries the Android Auto data. It has to be the USB-C port; the USB-A port can't power a Pi 4 | $8 |
| 2 × USB Bluetooth 5.x dongles | cheap ones work with some effort; see notes | $10 each |
| USB camera (UVC) with IR night vision, 90–120° lens | any webcam works; IR for the baby-cam use | $40 |
| vLinker FS (OBD-II to USB) | optional, for the Energy page | $50 |

The Pi's four USB ports are exactly full: two radios, camera, OBD adapter.

## About the code

**You cannot run the vehicle side.** To act as a phone toward Sync, the bridge presents an Android Auto device certificate, the same kind a real phone carries. Those are issued by Google. Mine is not something I can distribute, and there is no legitimate way for someone else to obtain one. Without it, Sync refuses the session. This is the single hard barrier between "my truck" and "a kit anyone can build". Questions about where to get a certificate will be closed without an answer; please don't.

**What you can do with it.** The phone-facing half (the Pi as a wireless head unit) needs no such certificate and is the same ground open-source head units cover. The compositor, the on-screen UI, the two-radio call bridge and the OBD-II poller with its Lightning request table are self-contained and readable. If you have a head unit you can legitimately present a device to, the vehicle side is there too.

**Quality.** It works daily in one truck. It is not a finished product. Since v0.65 it runs as a Buildroot image with a read-only root, A/B slots and signed updates, but there is still no install guide beyond `BUILDING.md`. Development happens in this repository: the `dev` branch is active development and is pushed often. Changes on `dev` that alter how the bridge behaves toward you or your phone are documented here as they land; the per-device Wi-Fi password and the Bluetooth pairing window, for example, are described under Disclaimers below. `main` only moves to releases that have proven themselves in daily use, each tagged `vN`.

**License.** GPL v3, forced by the aasdk dependency and fine by me. Third-party components are listed in `NOTICE.md`; which license covers which directory is in `LICENSE.md`. See `BUILDING.md` for dependencies, the build (Buildroot image or Raspberry Pi OS), the card install and the source layout.

## FAQ

**Does it modify the truck?** No. Nothing is flashed, no FORScan changes, no wiring beyond plugging into the USB and OBD ports. Unplug it and the truck is exactly as it was.

**Does the phone need an app?** No. It's standard wireless Android Auto from the phone's point of view.

**Lag?** Not noticeable in use. Video is hardware-decoded and re-encoded on the Pi; touch is passed straight through.

**iPhone / CarPlay?** No. The whole design is Android Auto on both sides.

**Other vehicles?** In principle anything with wired Android Auto. In practice I've only ever run it on a Lightning, and the OBD requests are Ford-specific.

**Can I buy one?** No.

## Disclaimers

- **Not affiliated with, endorsed by, or supported by Google or Ford.** Android, Android Auto, Pixel and Google are trademarks of Google LLC. Ford, F-150, Lightning and SYNC are trademarks of Ford Motor Company. Raspberry Pi is a trademark of Raspberry Pi Ltd. vLinker, FORScan, Torque, Car Scanner and Ottocast belong to their respective owners. Names are used only to describe what the software talks to or works with. The Android Auto logo appears in the "connecting" placeholder art only to show which picture is missing; it remains Google's trademark and is not covered by this project's licenses.
- **Use at your own risk.** This is a hobby project that intercepts your phone's connection to your vehicle. It can fail, freeze, or misbehave while you drive. Nothing here is a safety device. Do not interact with the bridge's screens while the vehicle is moving; set it up parked.
- **Updates are your responsibility.** The over-the-air updater installs only bundles signed with *your* key, and only if you built the image with your public key in it; without one it rejects every bundle. It also refuses a bundle whose signed version is not newer than the running build or does not match the version the server announces. You run the update server and provide the network connection it is reached over. An update is installed into the other slot and never restarts by itself; tapping "Restart into" (or Restart bridge / Reboot Pi) drops Android Auto for roughly 30 seconds, so do it parked.
- **Wi-Fi password.** If `ap_password` is not set, each device generates its own random password on first boot and hands it to paired phones over Bluetooth; set your own in the config if you prefer.
- **Bluetooth pairing.** Once a phone is paired, the bridge stops advertising itself. To add a phone, use Settings > Connections > Pair a phone (visible for 3 minutes); Reset Bluetooth also opens the window.
- **Bluetooth call bridge.** Calls are relayed between two Bluetooth radios, so call audio passes through the Pi. How well it works depends on the dongles and on the phone; a call can drop or go silent. Keep the phone itself usable for calls you cannot afford to lose.
- **GPS relay.** With GPS source set to Vehicle (the default) the truck's GPS position is sent to the phone, and from there to whatever Android Auto and its apps do with location, exactly as a factory head unit would. Set it to Phone if you prefer the phone's own GPS.
- **Preconditioning button.** It works by sending the vehicle's navigation channel a synthetic route to a charging stop, the same kind of message Google Maps sends. The cluster may show that destination even though it does not exist. What the truck does with it is Ford's behavior and may change with any SYNC update.
- **Logs on the SD card.** For troubleshooting the bridge keeps logs on the card's data partition. They include phone numbers of calls made and received, navigation destinations and turn-by-turn text, and with the optional `bt_monitor` setting a full Bluetooth capture that can contain call audio. Treat the card as private, and check your local law before recording calls.
- **No warranty**, as the GPL says in capitals.

## Status log

- 2026-12: v0.65. Buildroot image with read-only root, A/B slots and signed updates. Settings > Connections, vehicle GPS relay, HD calling as an experiment.
- 2026-11: OBD-II Energy page in first testing. Two-USB-radio call bridge replacing the Pi's onboard Bluetooth. Concept published.
- 2026-10: Daily-driver status. Calls through Sync's UI, preconditioning button, camera window with drag/pinch.
- 2026-09/10: Dual-session architecture working end to end on the truck.
