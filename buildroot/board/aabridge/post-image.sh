#!/bin/bash
# Assemble sdcard.img (A/B layout) and the signed update bundle aa-bridge.swu.
set -e
BOARD_DIR="$(dirname "$0")"
# optional per-builder settings kept out of git (e.g. AAB_SWU_PUB / AAB_SWU_KEY): buildroot/local.env, a shell fragment; the environment wins
LOCAL_ENV="$(dirname "$0")/../../local.env"; [ -f "$LOCAL_ENV" ] && . "$LOCAL_ENV"
GENIMAGE_TMP="${BUILD_DIR}/genimage.tmp"
cp -f "${BOARD_DIR}/autoboot.txt" "${BOARD_DIR}/cmdline-a.txt" "${BOARD_DIR}/cmdline-b.txt" "${BINARIES_DIR}/"
cp -f "${BOARD_DIR}/config.txt" "${BINARIES_DIR}/rpi-firmware/config.txt"
rm -rf "${GENIMAGE_TMP}"
genimage --rootpath "${TARGET_DIR}" --tmppath "${GENIMAGE_TMP}" --inputpath "${BINARIES_DIR}" --outputpath "${BINARIES_DIR}" --config "${BOARD_DIR}/genimage.cfg"
# ---- update bundle: boot FAT image + rootfs squashfs for either slot, signed with the owner's key when present
VER=$(cat "${TARGET_DIR}/etc/aa-bridge-build")
SWU="${BINARIES_DIR}/swu"; rm -rf "$SWU"; mkdir -p "$SWU"
cp "${BINARIES_DIR}/rootfs.squashfs" "$SWU/rootfs.squashfs"
cp "${BINARIES_DIR}/boot-a.vfat" "$SWU/boot-a.vfat"; cp "${BINARIES_DIR}/boot-b.vfat" "$SWU/boot-b.vfat"
# the build tag goes into sw-description, the signed part of the bundle: devices trust THIS version (aab-update), not aa-bridge-latest.version
# (sw-description and sw-description.sig must stay the first two cpio entries: aab-update-lib.sh reads them from there, like swupdate)
sed -e "s/@VERSION@/${VER}/" -e "s/@SHA_ROOT@/$(sha256sum "$SWU/rootfs.squashfs" | cut -d' ' -f1)/" \
    -e "s/@SHA_BOOTA@/$(sha256sum "$SWU/boot-a.vfat" | cut -d' ' -f1)/" -e "s/@SHA_BOOTB@/$(sha256sum "$SWU/boot-b.vfat" | cut -d' ' -f1)/" \
    "${BOARD_DIR}/sw-description.in" > "$SWU/sw-description"
KEY="${AAB_SWU_KEY:-}"
FILES="sw-description"
SIGNED=0
if [ -f "$KEY" ]; then openssl dgst -sha256 -sign "$KEY" "$SWU/sw-description" > "$SWU/sw-description.sig"; FILES="$FILES sw-description.sig"; SIGNED=1; echo "swu: signed with $KEY"; fi
( cd "$SWU" && for f in $FILES rootfs.squashfs boot-a.vfat boot-b.vfat; do echo "$f"; done | cpio -ov -H crc > "${BINARIES_DIR}/aa-bridge-${VER}.swu" 2>/dev/null )
if [ "$SIGNED" = 1 ]; then
    ln -sf "aa-bridge-${VER}.swu" "${BINARIES_DIR}/aa-bridge-latest.swu"
else   # a device only installs signed bundles: an unsigned one is never published as "latest"
    rm -f "${BINARIES_DIR}/aa-bridge-latest.swu"
    echo "################################################################################"
    echo "swu: WARNING: UNSIGNED bundle (no signing key at $KEY, set AAB_SWU_KEY)."
    echo "swu: devices refuse it; aa-bridge-latest.swu NOT created. Only sdcard.img is usable."
    echo "################################################################################"
fi
echo "images: ${BINARIES_DIR}/sdcard.img  ${BINARIES_DIR}/aa-bridge-${VER}.swu"
