################################################################################
# aasdk (opencardev fork, the commit the Pi OS build used)
################################################################################
AASDK_VERSION = 9bf6adf933665dee26532201719fac14a047ccf1
AASDK_SITE = $(call github,opencardev,aasdk,$(AASDK_VERSION))
AASDK_LICENSE = GPL-3.0
AASDK_LICENSE_FILES = LICENSE
AASDK_INSTALL_STAGING = YES
AASDK_DEPENDENCIES = boost libusb openssl protobuf host-protobuf
AASDK_CONF_OPTS = -DAASDK_BUILD_TESTS=OFF -DAASDK_TEST=OFF -DBUILD_TESTING=OFF -DAASDK_BUILD_BENCHMARKS=OFF \
	-DCMAKE_BUILD_TYPE=Release -DProtobuf_PROTOC_EXECUTABLE=$(HOST_DIR)/bin/protoc
# ControlServiceChannel.cpp announces AASDK_MAJOR.AASDK_MINOR (Android Auto protocol 1.6) to the head unit. The committed
# include/aasdk/Version.hpp defines them, but the header generated from Version.hpp.in (the library's date version) shadows it in an
# out-of-source build and lacks them -> build error. Put the constants into the template (CRLF file: use printf, not a patch).
define AASDK_ADD_PROTOCOL_VERSION
	grep -q AASDK_MAJOR $(@D)/include/aasdk/Version.hpp.in || \
	printf '#include <stdint.h>\r\nstatic const uint16_t AASDK_MAJOR = 1;\r\nstatic const uint16_t AASDK_MINOR = 6;\r\n' >> $(@D)/include/aasdk/Version.hpp.in
endef
AASDK_POST_PATCH_HOOKS += AASDK_ADD_PROTOCOL_VERSION

$(eval $(cmake-package))
