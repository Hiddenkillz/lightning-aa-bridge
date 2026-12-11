#!/bin/sh
# Host test for buildroot/.../aab-update-fetch + aab-update: only a strictly newer buildroot-YYYYMMDD[x] tag is staged (no downgrades), and the
# version that counts is the one in the bundle's SIGNED sw-description (an advertised .version that disagrees with it is refused).
# Runs copies of both scripts with their paths moved into a temp dir; wget, swupdate, mount and umount are stubbed. Bundles are real cpio
# archives signed with a throw-away RSA key the way post-image.sh signs them.   sh tests/update_fetch_test.sh [shell]
SH=${1:-sh}
ROOT=$(cd "$(dirname "$0")/.." && pwd)/buildroot/board/aabridge/rootfs_overlay
for t in openssl cpio; do command -v $t > /dev/null || { echo "update-fetch: needs $t"; exit 1; }; done
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
mkdir -p "$D/bin" "$D/run" "$D/lib" "$D/b"
paths() { sed -e "s#/etc/aa-bridge/update.conf#$D/update.conf#g" -e "s#/etc/aa-bridge-build#$D/build#g" -e "s#/etc/aa-bridge/update-staged#$D/staged#g" \
    -e "s#/run/#$D/run/#g" -e "s#/var/lib/aa-bridge#$D/lib#g" -e "s#/usr/local/sbin/aab-update #$D/bin/aab-update #g" \
    -e "s#/usr/local/lib/aab-update-lib.sh#$ROOT/usr/local/lib/aab-update-lib.sh#g" -e "s#/etc/swupdate/public.pem#$D/pub.pem#g" "$1"; }
paths "$ROOT/usr/local/sbin/aab-update-fetch" > "$D/fetch"
paths "$ROOT/usr/local/sbin/aab-update" > "$D/bin/aab-update"
openssl genrsa -out "$D/priv.pem" 2048 2>/dev/null && openssl rsa -in "$D/priv.pem" -pubout -out "$D/pub.pem" 2>/dev/null || { echo "update-fetch: openssl key"; exit 1; }
# bundle VERSION [forged|unsigned|otherkey] -> path of a .swu whose signed sw-description says VERSION
bundle() {
    o="$D/b/$(printf '%s' "$1-$2" | tr -c 'A-Za-z0-9-' _).swu"; [ -f "$o" ] && { echo "$o"; return; }
    w=$(mktemp -d "$D/b/w.XXXXXX"); head -c 3000 /dev/urandom > "$w/rootfs.squashfs"
    printf 'software =\n{\n\tversion = "%s";\n\thardware-compatibility: [ "rpi4" ];\n}\n' "$1" > "$w/sw-description"
    key="$D/priv.pem"; [ "$2" = otherkey ] && { openssl genrsa -out "$w/k.pem" 2048 2>/dev/null; key="$w/k.pem"; }
    openssl dgst -sha256 -sign "$key" "$w/sw-description" > "$w/sw-description.sig"
    [ "$2" = forged ] && sed -i 's/version = "[^"]*"/version = "buildroot-29991231"/' "$w/sw-description"   # edited after signing
    files="sw-description sw-description.sig rootfs.squashfs"; [ "$2" = unsigned ] && files="sw-description rootfs.squashfs"
    ( cd "$w" && for f in $files; do echo "$f"; done | cpio -o -H crc 2>/dev/null ) > "$o"; echo "$o"
}
cat > "$D/bin/wget" <<EOF
#!/bin/sh
for a; do case "\$a" in *.version) printf '%s\n' "\$REMOTE_VER"; exit 0;; --spider) echo "  Content-Length: \$(stat -c %s "\$BUNDLE")" >&2; exit 0;; esac; done
echo GET >> "$D/wgetlog"
o=; while [ \$# -gt 0 ]; do [ "\$1" = -O ] && o=\$2; shift; done; cat "\$BUNDLE" > "\$o"; exit 0
EOF
cat > "$D/bin/swupdate" <<EOF
#!/bin/sh
echo "SWUPDATE \$*" >> "$D/actions"
EOF
printf '#!/bin/sh\nexit 0\n' > "$D/bin/mount"; cp "$D/bin/mount" "$D/bin/umount"
printf '#!/bin/sh\nexec %s 0.05\n' "$(command -v sleep)" > "$D/bin/sleep"   # the fetcher polls the download every 2 s
chmod +x "$D/bin/"*
echo "url=http://server/aa-bridge-latest.swu" > "$D/update.conf"
fails=0
ok()  { echo "  ok   $*"; }
bad() { echo "  FAIL $*"; fails=$((fails+1)); }
reset_() { echo "$1" > "$D/build"; if [ -n "$2" ]; then echo "$2" > "$D/staged"; else rm -f "$D/staged"; fi; rm -f "$D/actions" "$D/wgetlog" "$D/lib/update"*; }
case_() {   # name running staged remote expect(stage|skip) [signed-version (default: remote) [forged|unsigned|otherkey]]
    reset_ "$2" "$3"; b=$(bundle "${6:-$4}" "$7")
    out=$(PATH="$D/bin:$PATH" REMOTE_VER="$4" BUNDLE="$b" $SH "$D/fetch" 2>&1); st=$(cat "$D/run/aab-update-status" 2>/dev/null)
    if [ -f "$D/actions" ]; then got=stage; else got=skip; fi
    stg=$(cat "$D/staged" 2>/dev/null)
    if [ "$got" = "$5" ] && { [ "$got" = skip ] || [ "$stg" = "${6:-$4}" ]; } && { [ "$got" = stage ] || [ "$stg" = "$3" ]; }; then
        ok "$1 ($got; status: $st)${out:+ -- $(printf "%s" "$out" | tail -n1)}"
    else bad "$1: expected $5, got $got, staged '$stg' [$out] status=$st"; fi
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
# the .version file is unsigned: the signed sw-description inside the bundle decides
case_ "advertised newer, signed older"      buildroot-20250105 "" buildroot-29991231 skip buildroot-20250101
case_ "advertised newer, signed other newer" buildroot-20250105 "" buildroot-20250107 skip buildroot-20250106
case_ "sw-description forged after signing" buildroot-20250101 "" buildroot-29991231 skip buildroot-20250102 forged
case_ "unsigned bundle"                     buildroot-20250101 "" buildroot-20250102 skip buildroot-20250102 unsigned
case_ "signed with another key"             buildroot-20250101 "" buildroot-20250102 skip buildroot-20250102 otherkey
# after a signed-version mismatch: the bundle is discarded, the same advertised version is not downloaded again (for a day), a new one is
reset_ buildroot-20250105 ""; b=$(bundle buildroot-20250101)
PATH="$D/bin:$PATH" REMOTE_VER=buildroot-29991231 BUNDLE="$b" $SH "$D/fetch" > /dev/null 2>&1
st=$(cat "$D/run/aab-update-status"); [ "$st" = "failed version mismatch" ] && [ ! -f "$D/lib/update.swu" ] && [ "$(cat "$D/lib/update.rejected")" = buildroot-29991231 ] \
    && ok "mismatch: bundle discarded, status '$st'" || bad "mismatch: status '$st', bundle/marker state wrong"
rm -f "$D/wgetlog"; PATH="$D/bin:$PATH" REMOTE_VER=buildroot-29991231 BUNDLE="$b" $SH "$D/fetch" > /dev/null 2>&1
[ ! -f "$D/wgetlog" ] && [ ! -f "$D/actions" ] && ok "mismatch: the same advertised version is not downloaded again" || bad "mismatch: re-downloaded"
b=$(bundle buildroot-20250106); PATH="$D/bin:$PATH" REMOTE_VER=buildroot-20250106 BUNDLE="$b" $SH "$D/fetch" > /dev/null 2>&1
[ -f "$D/actions" ] && [ "$(cat "$D/staged")" = buildroot-20250106 ] && [ ! -f "$D/lib/update.rejected" ] && ok "mismatch: a later genuine version still stages" || bad "mismatch: later version blocked"
# aab-update directly (the fetcher passes the advertised version; by hand there is none)
upd() {   # name running staged expect(stage|refuse) signed-version [forged|unsigned|otherkey] [advertised]
    reset_ "$2" "$3"; b=$(bundle "$5" "$6")
    out=$(PATH="$D/bin:$PATH" $SH "$D/bin/aab-update" "$b" $7 2>&1); rc=$?
    if [ -f "$D/actions" ] && [ $rc = 0 ]; then got=stage; elif [ $rc = 3 ] && [ ! -f "$D/actions" ]; then got=refuse; else got="rc=$rc"; fi
    if [ "$got" = "$4" ] && { [ "$got" = refuse ] || [ "$(cat "$D/staged")" = "$5" ]; }; then ok "aab-update: $1 ($got) -- $(printf '%s' "$out" | tail -n1)"
    else bad "aab-update: $1: expected $4, got $got [$out]"; fi
}
upd "fetcher, signed = advertised, newer"   buildroot-20250101 "" stage  buildroot-20250102 "" buildroot-20250102
upd "fetcher, signed older than advertised" buildroot-20250105 "" refuse buildroot-20250101 "" buildroot-20250109
upd "fetcher, signed = advertised, older"   buildroot-20250105 "" refuse buildroot-20250101 "" buildroot-20250101
upd "fetcher, not newer than staged"        buildroot-20250101 buildroot-20250103 refuse buildroot-20250102 "" buildroot-20250102
upd "by hand, older build (rollback)"       buildroot-20250105 "" stage  buildroot-20250101
upd "by hand, forged sw-description"        buildroot-20250101 "" refuse buildroot-20250102 forged
upd "by hand, unsigned"                     buildroot-20250101 "" refuse buildroot-20250102 unsigned
upd "by hand, another key"                  buildroot-20250101 "" refuse buildroot-20250102 otherkey
[ "$fails" -eq 0 ] && echo "update-fetch: ALL PASSED" || echo "update-fetch: $fails FAILED"
[ "$fails" -eq 0 ]
