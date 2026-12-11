# Cross-compile for the Pi 4 from x86_64 using the mounted Pi OS image as sysroot.
# Usage: cmake -DCMAKE_TOOLCHAIN_FILE=aarch64-sysroot.cmake -DSYSROOT=/path/to/mounted/rootfs ..
# Without -DSYSROOT: $AAB_SYSROOT, else ../mnt/root next to the source tree.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
if(NOT SYSROOT)
  if(DEFINED ENV{AAB_SYSROOT})
    set(SYSROOT $ENV{AAB_SYSROOT})
  else()
    get_filename_component(SYSROOT "${CMAKE_CURRENT_LIST_DIR}/../mnt/root" ABSOLUTE)
  endif()
endif()
set(CMAKE_SYSROOT ${SYSROOT})
set(CMAKE_C_COMPILER   aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_FIND_ROOT_PATH ${SYSROOT} ${SYSROOT}/usr/local)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
# pkg-config must look inside the sysroot, not the host
set(ENV{PKG_CONFIG_DIR} "")
set(ENV{PKG_CONFIG_LIBDIR} "${SYSROOT}/usr/lib/aarch64-linux-gnu/pkgconfig:${SYSROOT}/usr/share/pkgconfig:${SYSROOT}/usr/local/lib/pkgconfig")
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${SYSROOT}")
# Debian multiarch: libs live under /usr/lib/aarch64-linux-gnu, and absolute
# symlinks inside the sysroot need the linker to resolve them relative to it
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,-rpath-link,${SYSROOT}/usr/lib/aarch64-linux-gnu -Wl,-rpath-link,${SYSROOT}/lib/aarch64-linux-gnu -Wl,-rpath-link,${SYSROOT}/usr/local/lib")
