#!/bin/sh
# Peanuts Native on the AYN Thor (Asgard OS): starts one game, as the APK's GameActivity does, with the environment its launcher gives the host.
#   peanuts.sh <title ID>
# Next to this script:
#   bin/<title ID>/peanuts-linux, libnxhost.so    the host built for the title (asgard/build-thor.sh)
#   fonts/standard.ttf, nintendo_ext.ttf          the shared-font stand-ins (asgard/deploy.sh)
#   games/<title ID>/pack/                        the pack (scripts/pack_android.py: the rewritten code and the shader library)
#   games/<title ID>/game.env                     the game's dumps and options: DUMPS=<base>[|<update>] (NSP / XCI files, read in place), any DM_* line
#   keys/prod.keys                                the console's keys, for reading the dumps
#   data/                                          saves (data/save/<title ID>), temporary files, logs (data/logs)
# Settings for every game: data/env.txt; for one: games/<title ID>/game.env (KEY=VALUE lines; the last line wins, as env.txt on Android).
D="$(dirname "$(readlink -f "$0")")"
# peanuts.sh --live <pid>: Asgard's in-game menu changed the running game's options (its Peanuts Native page). The ones the host takes while the
# game runs go into its control file (DM_CTL, which the host reads every 100 ms): the frame rate cap, the console mode, Display and FSR. Each is
# the game's per-game option, else what the launch had before them (PEANUTS_BASE_<NAME>: env.txt, game.env), else the default: the pack's
# fps_target, handheld, fit, no FSR. The others take effect at the next start.
if [ "$1" = --live ]; then
  pid=${2:?usage: peanuts.sh --live <pid of peanuts-linux>}
  envof() { tr '\0' '\n' <"/proc/$pid/environ" | sed -n "s/^$1=//p" | head -n 1; }
  CTL=$(envof DM_CTL); S=$(envof ASGARD_SYSTEM); GM=$(envof ASGARD_GAME); PACK="$(readlink "/proc/$pid/cwd")/pack"
  [ -n "$CTL" ] && [ -n "$GM" ] || { echo "peanuts: --live: process $pid has no DM_CTL or ASGARD_GAME" >&2; exit 1; }
  now() {
    v=$( [ -f /etc/profile ] && . /etc/profile >/dev/null 2>&1; get_setting "peanuts_$1" "$S" "$GM" 2>/dev/null )
    case $v in *[!0-9]*) v= ;; esac
    [ -n "$v" ] || v=$(envof "PEANUTS_BASE_$(echo "$1" | tr a-z A-Z)")
    case $v in *[!0-9]*) v= ;; esac
    echo "$v"
  }
  fps=$(now fps_target); [ -n "$fps" ] || fps=$(awk -F '\t' '$1 == "fps_target" { print $2 + 0; exit }' "$PACK/game.tsv" 2>/dev/null)
  printf 'fps %s\nopmode %s\nenv DM_VK_STRETCH=%s\nenv DM_VK_FSR=%s\n' "${fps:-0}" "$(now opmode)" "$(now vk_stretch)" "$(now vk_fsr)" | sed 's/^opmode $/opmode 0/' >>"$CTL"
  exit 0
fi
ID=${1:?usage: peanuts.sh <title ID>}
G="$D/games/$ID"; B="$D/bin/$ID"; H="$D/data"
[ -x "$B/peanuts-linux" ] || { echo "peanuts: no host for $ID in $B" >&2; exit 1; }
[ -f "$G/pack/pack.tsv" ] || { echo "peanuts: no pack for $ID in $G/pack" >&2; exit 1; }
mkdir -p "$H/save/$ID" "$H/temp/$ID" "$H/root" "$H/aoc/$ID" "$H/cache" "$H/logs"
# One open dma-buf per GPU memory pool, and Turnip a file for each mapping: past 1024 files the kernel refuses (EMFILE) and the driver calls the device lost
ulimit -n "$(ulimit -Hn)" 2>/dev/null || ulimit -n 65536 2>/dev/null
d() { eval "[ -n \"\${$1+x}\" ]" || export "$1=$2"; }   # a default the caller's environment overrides
DUMPS=
[ -f "$H/env.txt" ] && { set -a; . "$H/env.txt"; set +a; }
[ -f "$G/game.env" ] && { set -a; . "$G/game.env"; set +a; }
[ -n "$DUMPS" ] || { echo "peanuts: DUMPS= is not set in $G/game.env" >&2; exit 1; }
# The profile's launch rows (engine frame-limit rows, FPSLocker writes and plans, dynamic-resolution floors, Unreal allocator rows), which the Android
# launcher passes from the profile and the generic host does not read itself (asgard/profile_env.py); env.txt, game.env and Asgard's options win
PROFILE_ENV=$(python3 "$D/profile_env.py" "$G/pack" 2>>"$H/logs/profile_env.log") || PROFILE_ENV=
while IFS= read -r kv; do case $kv in DM_*=*) d "${kv%%=*}" "${kv#*=}" ;; esac; done <<EOF
$PROFILE_ENV
EOF
# Asgard's per-game options (the entry's X-Asgard-Emulator=peanuts, PORT-2): each one set in the game's Settings > Emulator options >
# Peanuts Native is exported as DM_<NAME> ("peanuts fps target" = DM_FPS_TARGET), over env.txt and game.env; unset ones keep those
# files' values and the defaults below. The names are the image's catalogue's (es_features.cfg, "peanuts <name>").
FEATURES=${ASGARD_FEATURES:-/usr/share/asgard/es_features.cfg}
if [ -n "$ASGARD_GAME" ] && [ -f "$FEATURES" ]; then
  # what the launch has without them, for --live when an option goes back to unset
  for name in $(sed -n 's/^ *<feature name="peanuts \([a-z0-9 ]*\)">$/\1/p' "$FEATURES" | tr ' ' _); do
    K=$(echo "$name" | tr a-z A-Z); eval "export PEANUTS_BASE_$K=\"\${DM_$K-}\""
  done
  opts=$( [ -f /etc/profile ] && . /etc/profile >/dev/null 2>&1
    sed -n 's/^ *<feature name="peanuts \([a-z0-9 ]*\)">$/\1/p' "$FEATURES" | while read -r name; do
      key=$(echo "$name" | tr ' ' _)
      value=$(get_setting "peanuts_$key" "$ASGARD_SYSTEM" "$ASGARD_GAME" 2>/dev/null)
      case $value in ''|*[!0-9A-Za-z._-]*) ;; *) echo "DM_$(echo "$key" | tr a-z A-Z)=$value" ;; esac
    done)
  for kv in $opts; do export "$kv"; echo "peanuts: $kv (Asgard's per-game option)" >&2; done
fi
d DM_ROMFS "nsp:$DUMPS"
d DM_NX_KEYS "$D/keys/prod.keys"
d DM_SAVE "$H/save/$ID"
d DM_TEMP "$H/temp/$ID"
d DM_ROOT "$H/root"
d DM_AOC_DIR "$H/aoc/$ID"
d DM_FONT_DIR "$D/fonts"
d DM_CTL "$H/ctl.txt"
d DM_VK_PSO_ASYNC 2
d DM_OPMODE 0   # handheld (the host reads a number: 1 docked)
export HOME="$H" TMPDIR="$H/cache" PEANUTS_LIVE="$D/peanuts.sh"   # PEANUTS_LIVE: what Asgard's in-game menu runs with --live
LOG="$H/logs/$ID-$(date +%Y%m%d-%H%M%S).log"
ls -t "$H/logs/$ID"-*.log 2>/dev/null | tail -n +11 | while read -r f; do rm -f "$f"; done   # the last ten runs
cd "$G" || exit 1
exec "$B/peanuts-linux" "$G/pack" >"$LOG" 2>&1
