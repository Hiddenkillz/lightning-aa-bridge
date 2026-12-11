# Licenses

- **Software** (`src`, `tests`, `tools`, `scripts`, `systemd`, `config`, `buildroot`, `CMakeLists.txt`, `aarch64-sysroot.cmake`): GNU GPL v3, see `LICENSE`. Exceptions, each listed in `NOTICE.md`:
  - `src/ui/third_party/` (stb_image, stb_truetype): public domain or MIT.
  - `buildroot/board/aabridge/patches/linux/`: GPL 2.0 only, as a change to the Linux kernel.
- **Assets** (`assets`) are mixed:
  - Fonts (`assets/Lato-*.ttf`): SIL Open Font License 1.1 (`assets/Lato-OFL.txt`).
  - Icons (`assets/icons`): Apache 2.0.
  - Placeholder art (`assets/placeholders`): the camera art and layouts are GPL v3. The Android Auto logo in `android-auto-connecting.*` is a trademark of Google LLC and is not licensed by this project.
  - The generated files `src/ui/FontData.cpp`, `src/ui/IconData.cpp` and `src/ui/PlaceholderData.cpp` embed these assets and carry the same licenses as their sources.
- **Documentation and diagrams** (`README.md`, `BUILDING.md`, `NOTICE.md`, `docs`): CC BY-NC-SA 4.0. The screenshots in `docs/screenshots` show the placeholder art, including the Android Auto logo (see above).
