#!/bin/sh
# Host test of asgard/peanuts.sh: a fake install (a stub host that prints its environment), a stub get_setting and a catalogue
# with the "peanuts <name>" features. Checks Asgard's per-game options become DM_<NAME> over game.env, that unset ones keep
# game.env's value or the launcher's default, that a value with shell characters is refused, and nothing is read without ASGARD_GAME.
#   sh asgard/test_peanuts_sh.sh
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
ID=0100F2C0115B6000
mkdir -p "$T/pn/bin/$ID" "$T/pn/games/$ID/pack" "$T/stub"
cp "$HERE/peanuts.sh" "$T/pn/"
printf '#!/bin/sh\nenv | sort\n' > "$T/pn/bin/$ID/peanuts-linux"; chmod +x "$T/pn/bin/$ID/peanuts-linux"
: > "$T/pn/games/$ID/pack/pack.tsv"
printf "DUMPS='/roms/a b.xci|/roms/u.nsp'\nDM_VK_STRETCH=1\nDM_RUMBLE=0\n" > "$T/pn/games/$ID/game.env"
cat > "$T/features.cfg" <<'EOF'
  <emulator name="peanuts">
    <features>
      <feature name="peanuts opmode">
      <feature name="peanuts fps target">
      <feature name="peanuts vk stretch">
      <feature name="peanuts rumble">
      <feature name="peanuts vk fsr">
    </features>
  </emulator>
EOF
# get_setting <key> <system> <game>: the values a game's options page set, as ROCKNIX's does (a command here, the image's is a function)
cat > "$T/stub/get_setting" <<'EOF'
#!/bin/sh
[ "$2" = steam ] && [ "$3" = "Tears of the Kingdom.desktop" ] || exit 0
case $1 in peanuts_opmode) echo 1 ;; peanuts_fps_target) echo 30 ;; peanuts_vk_stretch) echo 0 ;; peanuts_vk_fsr) echo '1;touch /tmp/x' ;; esac
EOF
chmod +x "$T/stub/get_setting"
run() { PATH="$T/stub:$PATH" ASGARD_FEATURES="$T/features.cfg" "$@" sh "$T/pn/peanuts.sh" $ID 2>"$T/err"; cat "$(ls -t "$T/pn/data/logs/$ID"-*.log | head -1)"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
out=$(run env ASGARD_SYSTEM=steam "ASGARD_GAME=Tears of the Kingdom.desktop")
echo "$out" | grep -qx 'DM_OPMODE=1' || fail "set opmode not exported: $(echo "$out" | grep DM_OPMODE)"
echo "$out" | grep -qx 'DM_FPS_TARGET=30' || fail "fps target"
echo "$out" | grep -qx 'DM_VK_STRETCH=0' || fail "the per-game option must win over game.env"
echo "$out" | grep -qx 'DM_RUMBLE=0' || fail "an unset option keeps game.env's value"
echo "$out" | grep -q '^DM_VK_FSR=' && fail "a value with shell characters must be refused"
echo "$out" | grep -qx 'DM_ROMFS=nsp:/roms/a b.xci|/roms/u.nsp' || fail "DUMPS"
sleep 1   # a new log name
out=$(run env -u ASGARD_GAME)
echo "$out" | grep -qx 'DM_OPMODE=0' || fail "without Home the default is handheld (0)"
echo "$out" | grep -qx 'DM_VK_STRETCH=1' || fail "without Home game.env stays"
echo ok
