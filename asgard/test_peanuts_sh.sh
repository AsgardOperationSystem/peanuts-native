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
cp "$HERE/peanuts.sh" "$HERE/profile_env.py" "$T/pn/"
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
[ -z "$STUB_EMPTY" ] && [ "$2" = steam ] && [ "$3" = "Tears of the Kingdom.desktop" ] || exit 0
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
echo "$out" | grep -qx 'PEANUTS_BASE_VK_STRETCH=1' || fail "the launch's own value (game.env) is kept for --live"
echo "$out" | grep -qx 'PEANUTS_BASE_OPMODE=' || fail "an unset one is kept empty"
sleep 1   # a new log name
out=$(run env -u ASGARD_GAME)
echo "$out" | grep -qx 'DM_OPMODE=0' || fail "without Home the default is handheld (0)"
echo "$out" | grep -qx 'DM_VK_STRETCH=1' || fail "without Home game.env stays"
echo "$out" | grep -qx "PEANUTS_LIVE=$T/pn/peanuts.sh" || fail "PEANUTS_LIVE"

# The profile's launch rows (profile_env.py): an engine frame-limit row reaches the host; a game.env line of the same name wins
M=708bcaca873ea32bd82e00e83a1e26be
printf 'build\tmain=%s\n' $M > "$T/pn/games/$ID/pack/pack.tsv"
printf 'fps_lock\t%s\tvsyncs_i32\t0x2327b60/0x10/0x60/0x8/0xf14\t1\t0\tP5R present interval\nthermal_cap\t1\n' $M > "$T/pn/games/$ID/pack/game.tsv"
printf 'DM_THERMAL_CAP=0\n' >> "$T/pn/games/$ID/game.env"
sleep 1
out=$(run env -u ASGARD_GAME)
echo "$out" | grep -qx "DM_FPS_LOCK_ROWS=$M,vsyncs_i32,0x2327b60/0x10/0x60/0x8/0xf14,1,0,P5R present interval" || fail "the profile's frame-limit row: $(echo "$out" | grep FPS_LOCK)"
echo "$out" | grep -qx 'DM_THERMAL_CAP=0' || fail "game.env must win over the profile's rows"

# --live <pid>: the running game's options into its control file, from its own environment (a stand-in process in the game's folder)
printf 'name\tx\nfps_target\t60\n' > "$T/pn/games/$ID/pack/game.tsv"
(cd "$T/pn/games/$ID" && exec env DM_CTL="$T/ctl.txt" ASGARD_SYSTEM=steam "ASGARD_GAME=Tears of the Kingdom.desktop" PEANUTS_BASE_VK_FSR=1 \
   PEANUTS_BASE_OPMODE= sleep 30) &
pid=$!
live() { : > "$T/ctl.txt"; PATH="$T/stub:$PATH" "$@" sh "$T/pn/peanuts.sh" --live $pid; cat "$T/ctl.txt"; }
out=$(live env)
[ "$out" = "$(printf 'fps 30\nopmode 1\nenv DM_VK_STRETCH=0\nenv DM_VK_FSR=1')" ] || { kill $pid; fail "live with options set: $out"; }
out=$(live env STUB_EMPTY=1)
[ "$out" = "$(printf 'fps 60\nopmode 0\nenv DM_VK_STRETCH=\nenv DM_VK_FSR=1')" ] || { kill $pid; fail "live with none set: $out"; }
kill $pid
sh "$T/pn/peanuts.sh" --live 999999999 2>/dev/null && fail "--live of no process must fail"
echo ok
