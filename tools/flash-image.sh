#!/bin/bash
# Write the Buildroot card image and seed the data partition with your config, certificates and update settings.
# Usage: flash-image.sh <sdcard.img> <device e.g. /dev/sdc> --md-cert-dir DIR --hu-dir DIR [--conf aa-bridge.conf] [--set key=value ...] [--update-url URL]
#        [--prefs prefs.conf] [--seed-sdreq file]
set -euo pipefail
IMG=${1:?sdcard.img}; DEV=${2:?device}; shift 2
MDCERT=""; CONF=""; SETS=(); URL=""; HUDIR=""; SEEDSDREQ=""; PREFS=""
while [ $# -gt 0 ]; do case "$1" in
  --md-cert-dir) MDCERT="$2"; shift ;; --hu-dir) HUDIR="$2"; shift ;; --prefs) PREFS="$2"; shift ;; --seed-sdreq) SEEDSDREQ="$2"; shift ;; --conf) CONF="$2"; shift ;; --set) SETS+=("$2"); shift ;; --update-url) URL="$2"; shift ;;
  *) echo "unknown option $1"; exit 1 ;; esac; shift; done
[ -n "$MDCERT" ] || { echo "--md-cert-dir is required (md_cert.pem + md_key.pem)"; exit 1; }
[ -n "$HUDIR" ] && [ -f "$HUDIR/hu_cert.pem" ] && [ -f "$HUDIR/hu_key.pem" ] || { echo "--hu-dir DIR with hu_cert.pem + hu_key.pem is required (the Pi's head-unit role toward the phone: without them every phone session fails at TLS init)"; exit 1; }
lsblk -dno NAME,SIZE,TRAN "$DEV" | grep -q usb || { echo "$DEV is not a USB device: refusing"; exit 1; }
for p in "$DEV"*; do umount "$p" 2>/dev/null || true; done
echo "writing $IMG to $DEV ..."; dd if="$IMG" of="$DEV" bs=4M conv=fsync status=progress; sync; partprobe "$DEV"; sleep 2
# grow the data partition (p7) to the end of the card
P7="${DEV}7"; [ -b "$P7" ] || P7="${DEV}p7"
echo ", +" | sfdisk -N 4 --no-reread "$DEV" >/dev/null 2>&1 || echo "warning: could not grow the extended partition"   # p4 = MBR extended container of p5..p7
partprobe "$DEV"; sleep 1
echo ", +" | sfdisk -N 7 --no-reread "$DEV" >/dev/null 2>&1 || echo "warning: could not grow p7"; partprobe "$DEV"; sleep 1
e2fsck -fy "$P7" >/dev/null 2>&1 || true; resize2fs "$P7" >/dev/null 2>&1 || true
M=$(mktemp -d); mount "$P7" "$M"
mkdir -p "$M/aa-bridge" "$M/log" "$M/bluetooth" "$M/lib"
for f in md_cert.pem md_key.pem galroot_cert.pem; do [ -f "$MDCERT/$f" ] && install -m $([ "$f" = md_key.pem ] && echo 600 || echo 644) "$MDCERT/$f" "$M/aa-bridge/$f"; done
[ -n "$CONF" ] && install -m644 "$CONF" "$M/aa-bridge/aa-bridge.conf"
[ -n "$PREFS" ] && install -m644 "$PREFS" "$M/aa-bridge/prefs.conf"
install -m644 "$HUDIR/hu_cert.pem" "$M/aa-bridge/hu_cert.pem"; install -m600 "$HUDIR/hu_key.pem" "$M/aa-bridge/hu_key.pem"
[ -n "$SEEDSDREQ" ] && install -m644 "$SEEDSDREQ" "$M/aa-bridge/phone_sdreq.bin"
touch "$M/aa-bridge/aa-bridge.conf"
for kv in "${SETS[@]}"; do k=${kv%%=*}; sed -i "/^${k}=/d" "$M/aa-bridge/aa-bridge.conf"; echo "$kv" >> "$M/aa-bridge/aa-bridge.conf"; done
[ -n "$URL" ] && echo "url=$URL" > "$M/aa-bridge/update.conf"
echo "data partition: $(lsblk -dno SIZE "$P7") $(df -h "$M" | awk 'NR==2{print $2" total"}')"; echo "data partition seeded: $(ls "$M/aa-bridge" | tr '\n' ' ')"; openssl x509 -in "$M/aa-bridge/md_cert.pem" -noout -enddate 2>/dev/null
sync; umount "$M"; rmdir "$M"
echo "CARD-READY"
