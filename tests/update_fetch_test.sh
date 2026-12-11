#!/bin/sh
# Host test for buildroot/.../aab-update-fetch: only a strictly newer buildroot-YYYYMMDD[x] tag is staged (no downgrades).
# Runs a copy of the script with its paths moved into a temp dir and wget / aab-update stubbed.   sh tests/update_fetch_test.sh [shell]
SH=${1:-sh}
SRC=$(cd "$(dirname "$0")/.." && pwd)/buildroot/board/aabridge/rootfs_overlay/usr/local/sbin/aab-update-fetch
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
mkdir -p "$D/bin" "$D/run" "$D/lib"
sed -e "s#/etc/aa-bridge/update.conf#$D/update.conf#g" -e "s#/etc/aa-bridge-build#$D/build#g" -e "s#/etc/aa-bridge/update-staged#$D/staged#g" \
    -e "s#/run/#$D/run/#g" -e "s#/var/lib/aa-bridge#$D/lib#g" -e "s#/usr/local/sbin/aab-update #$D/bin/aab-update #g" "$SRC" > "$D/fetch"
cat > "$D/bin/wget" <<'EOF'
#!/bin/sh
for a; do case "$a" in *.version) printf '%s\n' "$REMOTE_VER"; exit 0;; --spider) echo "  Content-Length: 10" >&2; exit 0;; esac; done
o=; while [ $# -gt 0 ]; do [ "$1" = -O ] && o=$2; shift; done; printf '0123456789' > "$o"; exit 0
EOF
cat > "$D/bin/aab-update" <<EOF
#!/bin/sh
echo "\$2" > "$D/staged"; echo "STAGED \$2" >> "$D/actions"
EOF
chmod +x "$D/bin/wget" "$D/bin/aab-update"
echo "url=http://server/aa-bridge-latest.swu" > "$D/update.conf"
fails=0
case_() {   # name running staged remote expect(stage|skip)
    echo "$2" > "$D/build"; if [ -n "$3" ]; then echo "$3" > "$D/staged"; else rm -f "$D/staged"; fi; rm -f "$D/actions" "$D/lib/update.swu"*
    out=$(PATH="$D/bin:$PATH" REMOTE_VER="$4" $SH "$D/fetch" 2>&1); st=$(cat "$D/run/aab-update-status" 2>/dev/null)
    if [ -f "$D/actions" ]; then got=stage; else got=skip; fi
    if [ "$got" = "$5" ]; then echo "  ok   $1 ($got; status: $st)${out:+ -- $(printf "%s" "$out" | tail -n1)}"; else echo "  FAIL $1: expected $5, got $got [$out] status=$st"; fails=$((fails+1)); fi
}
case_ "newer date"                buildroot-20250101  ""                  buildroot-20250102  stage
case_ "same date, suffix added"   buildroot-20250101  ""                  buildroot-20250101a stage
case_ "suffix b after a"          buildroot-20250101a ""                  buildroot-20250101b stage
case_ "suffix aa after z"         buildroot-20250101z ""                  buildroot-20250101aa stage
case_ "older date (downgrade)"    buildroot-20250102  ""                  buildroot-20250101  skip
case_ "older suffix"              buildroot-20250101c ""                  buildroot-20250101b skip
case_ "no suffix < suffix"        buildroot-20250101a ""                  buildroot-20250101  skip
case_ "same as running"           buildroot-20250101  ""                  buildroot-20250101  skip
case_ "garbage from server"       buildroot-20250101  ""                  '../../x; rm -rf /'  skip
case_ "other tag form"            buildroot-20250101  ""                  v1.2.3               skip
case_ "running tag unorderable"   my-build            ""                  buildroot-20250102  skip
case_ "newer than staged"         buildroot-20250101  buildroot-20250102  buildroot-20250103  stage
case_ "older than staged"         buildroot-20250101  buildroot-20250103  buildroot-20250102  skip
case_ "equal to staged"           buildroot-20250101  buildroot-20250102  buildroot-20250102  skip
case_ "staged tag unorderable"    buildroot-20250101  staged              buildroot-20250102  stage
[ "$fails" -eq 0 ] && echo "update-fetch: ALL PASSED" || echo "update-fetch: $fails FAILED"
[ "$fails" -eq 0 ]
