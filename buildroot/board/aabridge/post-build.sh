#!/bin/bash
# Target rootfs fixups before it is packed.
set -e
T="${TARGET_DIR}"
# optional per-builder settings kept out of git (e.g. AAB_SWU_PUB / AAB_SWU_KEY): buildroot/local.env, a shell fragment; the environment wins
LOCAL_ENV="$(dirname "$0")/../../local.env"; [ -f "$LOCAL_ENV" ] && . "$LOCAL_ENV"
# squashfs root: these are overlay/bind points provided by /usr/sbin/aab-init
mkdir -p "$T/data" "$T/etc/aa-bridge" "$T/var/log" "$T/var/lib/bluetooth" "$T/var/lib/aa-bridge" "$T/run/aa-bridge"
# swupdate verification key (public half of your signing key: set AAB_SWU_PUB, or put it in buildroot/local.env), installed when present on the build host
PUB="${AAB_SWU_PUB:-}"
if [ -f "$PUB" ]; then install -D -m 0644 "$PUB" "$T/etc/swupdate/public.pem"
else
    echo "################################################################################"
    echo "post-build: WARNING: no update verification key ($PUB, set AAB_SWU_PUB): this image"
    echo "post-build: cannot install update bundles (swupdate refuses every one: fails closed)."
    echo "################################################################################"
fi
# swupdate hardware compatibility file: "<board> <revision>"; sw-description lists the revision ("rpi4")
printf 'aab rpi4\n' > "$T/etc/hwrevision"
# no getty / no network wait on a headless device
rm -f "$T/etc/systemd/system/getty.target.wants/"*
# A build with no root password (BR2_TARGET_GENERIC_ROOT_PASSWD="") must not give a passwordless console: lock root, and keep logind from
# spawning login prompts on VT switches. A build that sets a root password is left as it is.
if grep -q '^root::' "$T/etc/shadow" 2>/dev/null; then
	# '*' (not '!'): no password can ever match, but key-based SSH still works (dropbear refuses ANY login to a '!'-locked account)
	sed -i 's/^root::/root:*:/' "$T/etc/shadow"
	install -d "$T/etc/systemd/logind.conf.d"
	printf '[Login]\nNAutoVTs=0\nReserveVT=0\n' > "$T/etc/systemd/logind.conf.d/aab-novt.conf"
	ln -sf /dev/null "$T/etc/systemd/system/getty@tty1.service"
	echo "post-build: empty root password: root locked, no VT logins"
fi
# btmgmt: built by bluez5_utils (tools) but not installed by its Makefile; the bridge uses it for the device class and as the pairing fallback
BTMGMT=$(ls -d "${BUILD_DIR}"/bluez5_utils-*/tools/btmgmt 2>/dev/null | head -1)
if [ -n "$BTMGMT" ]; then install -D -m 0755 "$BTMGMT" "$T/usr/bin/btmgmt"; else echo "post-build: ERROR: btmgmt not found under ${BUILD_DIR}" >&2; exit 1; fi
# the stock wpa_supplicant units must not touch wlan0 (hostapd owns it; the optional home-network station script, not part of the public release, starts its own instance on a virtual interface)
for u in wpa_supplicant.service wpa_supplicant@.service wpa_supplicant-nl80211@.service wpa_supplicant-wired@.service; do
	rm -f "$T/etc/systemd/system/"*.wants/"$u" "$T/usr/lib/systemd/system/"*.wants/"$u"
	ln -sf /dev/null "$T/etc/systemd/system/$u"
done
# the stock dropbear unit listens on every interface (incl. the Android Auto network) with no key: never. Home mode starts its own, key-only,
# bound to the home-network address (the optional home-network station script, not part of the public release).
rm -f "$T/etc/systemd/system/"*.wants/dropbear.service "$T/usr/lib/systemd/system/"*.wants/dropbear.service
ln -sf /dev/null "$T/etc/systemd/system/dropbear.service"
# build tag override (post-build runs after the package install that writes the date tag)
[ -n "${AAB_BUILD_TAG:-}" ] && echo "${AAB_BUILD_TAG}" > "$T/etc/aa-bridge-build"
# journal lives on the data partition (/var/log bind): keep it bounded
install -d "$T/etc/systemd/journald.conf.d"
printf '[Journal]\nStorage=persistent\nSystemMaxUse=48M\nSystemMaxFileSize=8M\nMaxRetentionSec=30day\n' > "$T/etc/systemd/journald.conf.d/aab.conf"
