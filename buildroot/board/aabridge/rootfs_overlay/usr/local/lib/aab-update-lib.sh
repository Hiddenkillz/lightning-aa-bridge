# Shared by aab-update-fetch and aab-update (sourced, POSIX sh). Version ordering and the SIGNED version of a bundle.
#
# Versions are build tags buildroot-YYYYMMDD with an optional lower-case suffix (buildroot-20250102d).
# Order: date, then suffix length, then suffix ("" < a < z < aa). Anything else is not ordered.
ver_ok() { printf '%s\n' "$1" | grep -Eqx 'buildroot-[0-9]{8}[a-z]{0,4}'; }
ver_gt() {   # $1 > $2 (both ver_ok)
    _a=${1#buildroot-}; _b=${2#buildroot-}
    _da=$(printf '%s' "$_a" | cut -c1-8); _db=$(printf '%s' "$_b" | cut -c1-8); _sa=$(printf '%s' "$_a" | cut -c9-); _sb=$(printf '%s' "$_b" | cut -c9-)
    [ "$_da" != "$_db" ] && { [ "$_da" -gt "$_db" ]; return; }
    [ "${#_sa}" -ne "${#_sb}" ] && { [ "${#_sa}" -gt "${#_sb}" ]; return; }
    [ "$_sa" != "$_sb" ] && [ "$(printf '%s\n%s\n' "$_sa" "$_sb" | LC_ALL=C sort | tail -n1)" = "$_sa" ]
}
clean() { printf '%s' "$1" | head -c 200 | tr -cd 'A-Za-z0-9._-' | head -c 64; }   # an untrusted string, safe for logs / the status file

# swu_entry FILE OFFSET -> "NAME DATA_OFFSET SIZE NEXT_OFFSET" for the cpio (newc "070701" / crc "070702") entry at OFFSET; fails on anything else.
# Plain tail/head/cut/printf: no dependency on which cpio implementation (if any) the image has.
swu_entry() {
    _h=$(tail -c +$(($2 + 1)) "$1" 2>/dev/null | head -c 110)
    [ "${#_h}" -eq 110 ] || return 1
    case "$(printf '%s' "$_h" | cut -c1-6)" in 070701|070702) ;; *) return 1 ;; esac
    printf '%s' "$_h" | cut -c7- | grep -Eqx '[0-9A-Fa-f]{104}' || return 1
    _fs=$(printf '%d' "0x$(printf '%s' "$_h" | cut -c55-62)"); _ns=$(printf '%d' "0x$(printf '%s' "$_h" | cut -c95-102)")
    [ "$_ns" -ge 2 ] && [ "$_ns" -le 256 ] || return 1
    _n=$(tail -c +$(($2 + 111)) "$1" 2>/dev/null | head -c $((_ns - 1)))
    _d=$(( ($2 + 110 + _ns + 3) / 4 * 4 ))
    echo "$_n $_d $_fs $(( (_d + _fs + 3) / 4 * 4 ))"
}

# swu_signed_version FILE.swu PUBKEY -> prints the version from the bundle's sw-description, ONLY if sw-description.sig verifies against PUBKEY.
# This is the check swupdate itself makes (CONFIG_SIGALG_RAWRSA: RSA PKCS#1 v1.5 over SHA-256 of sw-description, the first two cpio entries;
# post-image.sh signs with "openssl dgst -sha256 -sign"), done here BEFORE swupdate so the version can be checked before anything is written.
# A forged sw-description fails the signature; a genuine one carries the true version. Errors go to stderr; returns non-zero on any failure.
swu_signed_version() {
    _swu=$1; _pub=$2
    [ -f "$_pub" ] || { echo "no public key ($_pub): cannot verify" >&2; return 1; }
    set -- $(swu_entry "$_swu" 0) ; [ "$1" = sw-description ] || { echo "first entry is not sw-description" >&2; return 1; }
    _doff=$2; _dsz=$3; _next=$4
    [ "$_dsz" -gt 0 ] && [ "$_dsz" -le 65536 ] || { echo "sw-description size $_dsz out of range" >&2; return 1; }
    set -- $(swu_entry "$_swu" "$_next") ; [ "$1" = sw-description.sig ] || { echo "second entry is not sw-description.sig (unsigned bundle)" >&2; return 1; }
    _soff=$2; _ssz=$3
    [ "$_ssz" -gt 0 ] && [ "$_ssz" -le 4096 ] || { echo "signature size $_ssz out of range" >&2; return 1; }
    _t=$(mktemp -d "${TMPDIR:-/run}/aab-swu.XXXXXX") || return 1
    tail -c +$((_doff + 1)) "$_swu" | head -c "$_dsz" > "$_t/d"
    tail -c +$((_soff + 1)) "$_swu" | head -c "$_ssz" > "$_t/s"
    if ! openssl dgst -sha256 -verify "$_pub" -signature "$_t/s" "$_t/d" > /dev/null 2>&1; then
        rm -rf "$_t"; echo "sw-description signature does NOT verify" >&2; return 1
    fi
    _v=$(sed -n 's/^[[:space:]]*version[[:space:]]*[=:][[:space:]]*"\([^"]*\)".*/\1/p' "$_t/d" | head -n1)
    rm -rf "$_t"
    [ -n "$_v" ] || { echo "signed sw-description has no version" >&2; return 1; }
    printf '%s\n' "$_v"
}
