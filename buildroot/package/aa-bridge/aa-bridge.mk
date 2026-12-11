################################################################################
# aa-bridge: built from the local source tree (AA_BRIDGE_SRC, default: the repo
# that contains this Buildroot external tree)
################################################################################
AA_BRIDGE_VERSION = local
AA_BRIDGE_SITE = $(if $(AA_BRIDGE_SRC),$(AA_BRIDGE_SRC),$(BR2_EXTERNAL_AA_BRIDGE_PATH)/..)
AA_BRIDGE_SITE_METHOD = local
AA_BRIDGE_LICENSE = GPL-3.0
AA_BRIDGE_LICENSE_FILES = LICENSE
AA_BRIDGE_DEPENDENCIES = aasdk gstreamer1 gst1-plugins-base libglib2 bluez5_utils openssl protobuf libusb host-protobuf
AA_BRIDGE_CONF_OPTS = -DCMAKE_BUILD_TYPE=Release -DAA_BRIDGE_DEBUG_SENSORS=$(if $(BR2_PACKAGE_AA_BRIDGE_DEBUG_SENSORS),ON,OFF)
AA_BRIDGE_SUPPORTS_IN_SOURCE_BUILD = NO

define AA_BRIDGE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/buildroot-build/aa-bridge $(TARGET_DIR)/usr/local/bin/aa-bridge
	for s in aa-bridge-setup.sh aa-bridge-health.sh aa-bridge-apwatch.sh aa-bridge-snapshot.sh; do \
		$(INSTALL) -D -m 0755 $(@D)/scripts/$$s $(TARGET_DIR)/usr/local/bin/$$s; done
	$(INSTALL) -D -m 0644 $(@D)/systemd/aa-bridge.service $(TARGET_DIR)/usr/lib/systemd/system/aa-bridge.service
	$(INSTALL) -D -m 0644 $(@D)/systemd/aa-bridge-btmon.service $(TARGET_DIR)/usr/lib/systemd/system/aa-bridge-btmon.service
	$(INSTALL) -D -m 0644 $(@D)/systemd/journald.conf.d/persist.conf $(TARGET_DIR)/etc/systemd/journald.conf.d/persist.conf
	echo "buildroot-$(shell date +%Y%m%d)" > $(TARGET_DIR)/etc/aa-bridge-build
endef
define AA_BRIDGE_INSTALL_INIT_SYSTEMD
	mkdir -p $(TARGET_DIR)/etc/systemd/system/multi-user.target.wants
	ln -sf /usr/lib/systemd/system/aa-bridge.service $(TARGET_DIR)/etc/systemd/system/multi-user.target.wants/aa-bridge.service
endef
$(eval $(cmake-package))
