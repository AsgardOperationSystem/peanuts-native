#!/bin/sh
# Copy Peanuts Native for one game to the AYN Thor: the host (build-thor/<title ID>), peanuts.sh, the shared-font stand-ins, the pack, the keys,
# the game's game.env and a Home entry. The game's dumps stay where they are on the Thor (game.env names them).
#   asgard/deploy.sh <title ID> <pack folder> <name> <dumps on the Thor: base[|update]> [<prod.keys>]
#   THOR=root@<the Thor> (required), DEST="/storage/games-external/PC Games/Peanuts Native"
#   COMPANION=<a companion package folder, the one holding dualscreen/> (optional): installed whole as
#     games/<title ID>/peanuts/<COMPANION_NAME, default its folder name>, e.g. Persona5Royal
#   BUILD_ID=<the game's full build ID, hex> (optional): kept in game.env as PN_BUILD_ID, padded to 64 digits; the host
#     otherwise passes only the first 16 bytes, and companion modules that match the whole ID refuse to start
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
ID=$1; PACK=$2; NAME=$3; DUMPS=$4; KEYS=$5
[ -n "$DUMPS" ] || { sed -n '2,5p' "$0"; exit 2; }
THOR=${THOR:?set THOR=root@<the Thor address>}
DEST=${DEST:-/storage/games-external/PC Games/Peanuts Native}
PY=${PY:-$HERE/pn-env/bin/python}
STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/bin/$ID" "$STAGE/fonts" "$STAGE/games/$ID" "$STAGE/keys"
cp "$HERE/build-thor/$ID/peanuts-linux" "$HERE/build-thor/$ID/libnxhost.so" "$STAGE/bin/$ID/"
cp "$HERE/asgard/peanuts.sh" "$STAGE/"
cp "$HERE/dm/third_party/fonts/NotoSans-Regular-subset.ttf" "$STAGE/fonts/standard.ttf"
"$PY" "$HERE/asgard/add_white_square.py" "$STAGE/fonts/standard.ttf" >/dev/null   # U+25A1, the fallback glyph games look up (Link's Awakening crashes without it)
cp "$HERE/dm/third_party/fonts/OFL.txt" "$STAGE/fonts/"
"$PY" "$HERE/dm/tools/make_ext_font.py" "$STAGE/fonts/nintendo_ext.ttf" "$HERE/dm/third_party/fonts/NotoSans-Regular-subset.ttf" >/dev/null
printf "DUMPS='%s'\n" "$DUMPS" > "$STAGE/games/$ID/game.env.new"
[ -n "$KEYS" ] && cp "$KEYS" "$STAGE/keys/prod.keys"
cat > "$STAGE/$NAME.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=$NAME
Comment=$NAME running natively through Peanuts Native, from your own game and update.
Exec="$DEST/peanuts.sh" $ID
X-Asgard-Kill=peanuts-linux
X-Asgard-Emulator=peanuts
Terminal=false
Categories=Game;
EOF
ssh "$THOR" "mkdir -p '$DEST/games/$ID/pack' '$DEST/data'"
tar -C "$STAGE" -cf - bin fonts keys peanuts.sh "games/$ID/game.env.new" | ssh "$THOR" "cd '$DEST' && tar -xf - && chmod 600 keys/prod.keys 2>/dev/null; cd 'games/$ID' && { [ -f game.env ] || mv game.env.new game.env; rm -f game.env.new; }"
# the pack replaced whole (the Thor has no rsync)
ssh "$THOR" "rm -rf '$DEST/games/$ID/pack' && mkdir -p '$DEST/games/$ID/pack'"
tar -C "$PACK" -cf - . | ssh "$THOR" "cd '$DEST/games/$ID/pack' && tar -xf -"
if [ -n "$COMPANION" ]; then
  CN=${COMPANION_NAME:-$(basename "$COMPANION")}
  [ -f "$COMPANION/dualscreen/manifest.json" ] || { echo "no dualscreen/manifest.json in $COMPANION" >&2; exit 2; }
  ssh "$THOR" "rm -rf '$DEST/games/$ID/peanuts/$CN.new' && mkdir -p '$DEST/games/$ID/peanuts/$CN.new'"
  tar -C "$COMPANION" -cf - . | ssh "$THOR" "cd '$DEST/games/$ID/peanuts' && tar -C '$CN.new' -xf - && rm -rf '$CN' && mv '$CN.new' '$CN'"
fi
if [ -n "$BUILD_ID" ]; then
  B=$(printf '%s' "$BUILD_ID" | tr a-f A-F)
  case $B in *[!0-9A-F]*|'') echo "BUILD_ID is not hex: $BUILD_ID" >&2; exit 2;; esac
  while [ ${#B} -lt 64 ]; do B=${B}0; done
  ssh "$THOR" "cd '$DEST/games/$ID' && sed -i '/^PN_BUILD_ID=/d' game.env && echo 'PN_BUILD_ID=$B' >> game.env"
fi
scp -q "$STAGE/$NAME.desktop" "$THOR:/storage/.local/share/applications/"
echo "deployed $ID to $THOR:$DEST"
