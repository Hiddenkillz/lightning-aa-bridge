#!/bin/sh
# Host test: src/Config.h and scripts/aa-bridge-setup.sh read aa-bridge.conf the same way (the setup script gives hostapd the AP password, the
# daemon hands the same password to the phone over Bluetooth: if they disagree the phone cannot join).   sh tests/config_parse_test.sh
cd "$(dirname "$0")/.." || exit 1
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cat > "$D/print.cpp" <<'EOF'
#include "Config.h"
int main(int, char** v) { Config c = Config::load(v[1], Config(), true); c = Config::load(v[2], c, true);   // same layering as main.cpp
    std::cout << "ap_password=[" << c.ap_password << "]\nap_ssid=[" << c.ap_ssid << "]\nbt_name=[" << c.bt_name << "]\nap_iface=[" << c.ap_iface << "]\n"; }
EOF
g++ -std=c++17 -Isrc "$D/print.cpp" -o "$D/print" || { echo "config-parse: build FAILED"; exit 1; }
# the setup script's own two functions, taken from the script itself
sed -n '/^conf_in() /p;/^conf() /p' scripts/aa-bridge-setup.sh > "$D/fns.sh"
[ "$(wc -l < "$D/fns.sh")" -eq 2 ] || { echo "config-parse: conf_in/conf not found in aa-bridge-setup.sh"; exit 1; }
shell_side() { CONF=$1 DEFAULTS=$2 sh -c ". '$D/fns.sh'; for k in ap_password ap_ssid bt_name ap_iface; do printf '%s=[%s]\n' \$k \"\$(conf \$k)\"; done"; }
fails=0
case_() {   # name expected-ap_password expected-ap_ssid ; conf file in $D/c, defaults in $D/d
    a=$("$D/print" "$D/d" "$D/c"); b=$(shell_side "$D/c" "$D/d")
    pw=$(printf '%s\n' "$a" | sed -n 's/^ap_password=\[\(.*\)\]$/\1/p'); ss=$(printf '%s\n' "$a" | sed -n 's/^ap_ssid=\[\(.*\)\]$/\1/p')
    if [ "$a" = "$b" ] && [ "$pw" = "$2" ] && [ "$ss" = "$3" ]; then echo "  ok   $1 (password [$pw], ssid [$ss])"
    else echo "  FAIL $1: daemon:"; printf '%s\n' "$a"; echo "  setup script:"; printf '%s\n' "$b"; echo "  expected password [$2] ssid [$3]"; fails=$((fails+1)); fi
}
printf 'ap_ssid=AABridge\nap_password=\nbt_name=AA-Bridge\nap_iface=wlan0\n' > "$D/d"
printf 'ap_password=MyOwnSecret99\n' > "$D/c";                          case_ "plain"                         MyOwnSecret99 AABridge
printf 'ap_password = MyOwnSecret99\n' > "$D/c";                        case_ "spaces around ="               MyOwnSecret99 AABridge
printf '  ap_password\t=\tMyOwnSecret99  \t\n' > "$D/c";                case_ "leading/trailing space and tabs" MyOwnSecret99 AABridge
printf 'ap_password=MyOwnSecret99\r\nap_ssid = My Car \r\n' > "$D/c";   case_ "CRLF line ends, inner space kept" MyOwnSecret99 "My Car"
printf 'ap_password=first-one-1\nap_password=second-one-2\n' > "$D/c";  case_ "key twice: last wins"          second-one-2 AABridge
printf '# ap_password=commented\n  # ap_ssid=x\nap_ssid=Other\n' > "$D/c"; case_ "comment lines ignored"      "" Other
printf 'ap_password =  \n' > "$D/c";                                    case_ "only spaces = empty (generated)" "" AABridge
printf 'ap_password=pass=with=eq\n' > "$D/c";                           case_ "= inside the value"            pass=with=eq AABridge
printf 'ap_password_old=nope12345\nbt_name = Bridge Phone\n' > "$D/c";  case_ "longer key is another key"     "" AABridge
[ "$fails" -eq 0 ] && echo "config-parse: ALL PASSED" || echo "config-parse: $fails FAILED"
[ "$fails" -eq 0 ]
