#!/bin/bash
# Every test that builds and runs on a plain x86 host (no aasdk, no ARM sysroot, no hardware). Prints one line per suite and a summary.
#   tests/host_tests.sh            GLIB_ROOT=<dir with usr/include/glib-2.0 ...> for the GLib/GStreamer suites (skipped when absent)
cd "$(dirname "$0")/.." || exit 1
O=${TMPDIR:-/tmp}/aab-host-tests; rm -rf "$O"; mkdir -p "$O"
bad=0
res() { if [ "$2" = 0 ]; then echo "ok    $1"; else echo "FAIL  $1  (log: $O/$1.log)"; bad=$((bad+1)); fi; }
run() { local name=$1; shift; ( "$@" ) > "$O/$name.log" 2>&1; res "$name" $?; }
C="g++ -std=c++17 -O1 -pthread"
UI="src/ui/Menu.cpp src/ui/Gfx.cpp src/ui/FontData.cpp src/ui/IconData.cpp src/ui/Placeholder.cpp src/ui/PlaceholderData.cpp"
run appass      sh -c "$C -Isrc tests/appass_test.cpp -o $O/appass && $O/appass | grep -q 'ALL PASSED'"
run update-fetch sh -c "sh tests/update_fetch_test.sh | tee /dev/stderr | grep -q 'ALL PASSED'"
run config-parse sh -c "sh tests/config_parse_test.sh | tee /dev/stderr | grep -q 'ALL PASSED'"
for F in "" "-DAA_BRIDGE_DEBUG_SENSORS"; do
  tag=menu${F:+-bench}
  run "$tag-build" sh -c "$C $F -Isrc -Isrc/ui tests/menu_test.cpp $UI -o $O/$tag"
  for g in "1042 1080" "694 720" "1280 720"; do run "$tag-${g// /x}" sh -c "cd $O && ./$tag $g | tail -3 | grep -q 'ALL PASSED'"; done
done
run ui          sh -c "cd tests && $C -I../src/ui ui_test.cpp -o $O/ui && $O/ui"
run avrelay     sh -c "$C -Isrc tests/avrelay_test.cpp -o $O/avrelay && $O/avrelay"
run wifiwatch   sh -c "$C -Isrc tests/wifiwatch_test.cpp -o $O/wifiwatch && $O/wifiwatch"
run apwatch     sh -c "bash tests/apwatch_test.sh | grep -q 'ALL PASSED'"
run setup-syntax bash -n scripts/aa-bridge-setup.sh
if [ -n "$GLIB_ROOT" ] && [ -d "$GLIB_ROOT/usr/include/glib-2.0" ]; then
  R=$GLIB_ROOT; L=/usr/lib/x86_64-linux-gnu
  INC="-I$R/usr/include/gstreamer-1.0 -I$R/usr/include/glib-2.0 -I$R/usr/lib/x86_64-linux-gnu/glib-2.0/include -I$R/usr/include/gio-unix-2.0 -I$R/usr/include -I$R/usr/include/x86_64-linux-gnu"
  T="$O/takeover-src"; cp -r src "$T"; cp tests/stubs/HuSession.h "$T/headunit/HuSession.h"
  run takeover    sh -c "$C -I$T $INC tests/takeover_test.cpp $T/headunit/HeadUnit.cpp -o $O/takeover && $O/takeover | grep -q 'ALL PASSED'"
  run bt-bootstrap sh -c "$C -Isrc $INC tests/bt_bootstrap_test.cpp src/headunit/BtBootstrap.cpp src/btcall/CallBridge.cpp -o $O/btb $L/libgio-2.0.so.0 $L/libgobject-2.0.so.0 $L/libglib-2.0.so.0 -lbluetooth && $O/btb | grep -q 'ALL PASSED'"
  run bt-dbus-build sh -c "$C -Isrc $INC tests/bt_dbus_test.cpp src/headunit/BtBootstrap.cpp src/btcall/CallBridge.cpp -o $O/btd $L/libgio-2.0.so.0 $L/libgobject-2.0.so.0 $L/libglib-2.0.so.0 -lbluetooth"
  [ "${SKIP_BT_DBUS:-0}" = 1 ] || run bt-dbus sh -c "python3 tests/bt_dbus_test.py all $O/btd - | tee /dev/stderr | tail -1 | grep -q 'ALL PASSED'"
  for f in src/ui/UiController.cpp src/main.cpp src/headunit/HeadUnit.cpp; do for F in "" "-DAA_BRIDGE_DEBUG_SENSORS"; do
    run "syntax-$(basename $f .cpp)${F:+-bench}" g++ -std=c++17 -fsyntax-only $F -Isrc -Isrc/ui $INC $f; done; done
else echo "skip  GLib suites (set GLIB_ROOT)"; fi
echo; [ $bad = 0 ] && echo "HOST TESTS: ALL PASSED" || echo "HOST TESTS: $bad FAILED"
[ $bad = 0 ]
