#!/bin/sh
# The tower's packaging (TOWER-BUILD.md TB-P5, row 176, WTB-8):
#   - the template unit verifies, and its exposure under systemd-analyze
#     security is at most 2.0 (threshold 20; it is 1.2 when written);
#   - it runs as its own user, never root, with no secret on its command line;
#   - each instance has its own configuration and state folder (%i);
#   - every example configuration passes --check, without a state_dir (the
#     unit's STATE_DIRECTORY), and the same configuration naming mainnet, or
#     carrying a password, is refused;
#   - the release binary refuses to run as root.
# packaging.sh RELEASE_EXE DEPLOY_DIR WORKDIR. Parts needing systemd-analyze
# or setpriv are skipped where those are missing; exit 77 if nothing ran.
set -u
EXE=$1
DEPLOY=$2
WORK=$3
UNIT=$DEPLOY/gazpacho-tower@.service
fails=0
ran=0
ok() { echo "ok: $1"; ran=$((ran + 1)); }
bad() { echo "FAIL: $1"; fails=$((fails + 1)); }
rm -rf "$WORK"
mkdir -p "$WORK/state"
# As root, the unprivileged runs use copies in a fresh temporary folder: the
# build tree may sit where that user cannot reach.
if [ "$(id -u)" = 0 ]; then
  T=$(mktemp -d)
  trap 'rm -rf "$T"' EXIT
  cp "$EXE" "$T/gazpacho-tower"
  cp "$DEPLOY"/*.conf.example "$T/"
  chmod 755 "$T"
  chmod 644 "$T"/*.conf.example
  EXE=$T/gazpacho-tower
  CONFS=$T
  STATE=$T/state
  mkdir -p "$STATE"
  chown 65534:65534 "$STATE"
else
  CONFS=$DEPLOY
  STATE=$WORK/state
fi

# as an unprivileged user when this runs as root
as_user() {
  if [ "$(id -u)" = 0 ]; then
    if command -v setpriv >/dev/null 2>&1; then
      setpriv --reuid=65534 --regid=65534 --clear-groups "$@"
    else
      return 77
    fi
  else
    "$@"
  fi
}

grep -q '^User=gazpacho-tower$' "$UNIT" && ! grep -q '^User=root' "$UNIT" && ok "the unit runs as its own user" || bad "User="
grep -q '^ExecStart=/usr/local/bin/gazpacho-tower --config /etc/gazpacho-tower/%i.conf$' "$UNIT" \
  && ok "one configuration per instance, nothing secret on the command line" || bad "ExecStart"
grep -q '^StateDirectory=gazpacho-tower/%i$' "$UNIT" && grep -q '^ReadWritePaths=%S/gazpacho-tower/%i$' "$UNIT" \
  && ok "one state folder per instance, the only writable path" || bad "StateDirectory"
for k in NoNewPrivileges=yes ProtectSystem=strict ProtectHome=yes PrivateTmp=yes CapabilityBoundingSet= \
         'RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX' MemoryDenyWriteExecute=yes; do
  grep -qx "$k" "$UNIT" && ok "$k" || bad "missing $k"
done
if grep -qi 'password\|Environment=' "$UNIT"; then bad "a password or environment in the unit"; else ok "no password, no environment"; fi

if command -v systemd-analyze >/dev/null 2>&1; then
  sed "s|/usr/local/bin/gazpacho-tower|$EXE|" "$UNIT" > "$WORK/gazpacho-tower@signet.service"
  if systemd-analyze verify "$WORK/gazpacho-tower@signet.service" 2>"$WORK/verify.err"; then
    ok "systemd-analyze verify"
  else
    grep "gazpacho-tower" "$WORK/verify.err"
    bad "systemd-analyze verify"
  fi
  if systemd-analyze security --offline=yes --threshold=20 "$WORK/gazpacho-tower@signet.service" > "$WORK/security.txt" 2>&1; then
    ok "exposure $(grep -o 'level for .*: [0-9.]*' "$WORK/security.txt" | awk '{print $NF}') within 2.0"
  else
    tail -2 "$WORK/security.txt"
    bad "exposure above 2.0"
  fi
fi

for net in signet testnet4 regtest; do
  conf=$CONFS/$net.conf.example
  if grep -q '^state_dir' "$conf"; then bad "$net: a state_dir in the example"; fi
  out=$(STATE_DIRECTORY=$STATE as_user "$EXE" --config "$conf" --check 2>&1); rc=$?
  [ $rc = 77 ] && continue
  [ $rc = 0 ] && echo "$out" | grep -q "network $net" && ok "$net: the example passes --check" || bad "$net: $out"
  sed 's/^network=.*/network=main/' "$conf" > "$STATE/../main-$net.conf"
  out=$(STATE_DIRECTORY=$STATE as_user "$EXE" --config "$STATE/../main-$net.conf" --check 2>&1); rc=$?
  [ $rc = 2 ] && echo "$out" | grep -q "mainnet is refused" && ok "$net: the same naming main is refused" || bad "main: $out"
  { cat "$conf"; echo "rpc_password=x"; } > "$STATE/../pw-$net.conf"
  out=$(STATE_DIRECTORY=$STATE as_user "$EXE" --config "$STATE/../pw-$net.conf" --check 2>&1); rc=$?
  [ $rc = 2 ] && echo "$out" | grep -q "cookie file only" && ok "$net: a password key is refused" || bad "password: $out"
done
if [ "$(id -u)" = 0 ]; then
  out=$(STATE_DIRECTORY=$STATE "$EXE" --config "$CONFS/signet.conf.example" --check 2>&1); rc=$?
  [ $rc = 2 ] && echo "$out" | grep -q "root" && ok "the release binary refuses root" || bad "root: $out"
fi
[ $ran = 0 ] && exit 77
[ $fails = 0 ] && { echo "tower_packaging: ok"; exit 0; }
echo "$fails failure(s)"
exit 1
