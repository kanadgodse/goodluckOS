#!/bin/sh
# Run DraStic (copied from the stock card by tools/k36-import-stock.sh) from /home/player/drastic,
# where it finds config/ and system/, with the goodluckOS helpers:
#  - drastic_shim.so (LD_PRELOAD, DraStic only) fixes the game screens' picture format and
#    enlarges the menu;
#  - drastic-keys turns the hotkey combos and the left stick into the keys DraStic binds.
# Usage: launch.sh GAME
DIR=/home/player/drastic
SHARE=/usr/share/drastic-helpers

cd "$DIR" || { echo "DraStic not found in $DIR: see tools/k36-import-stock.sh" >&2; exit 1; }
[ -x ./drastic ] || { echo "No executable $DIR/drastic" >&2; exit 1; }
mkdir -p config
[ -f config/drastic.cfg ] || cp "$SHARE/drastic.cfg" config/drastic.cfg

drastic-keys 2>/tmp/drastic-keys.log &
KEYS=$!
sleep 0.3   # let the virtual keyboard appear before SDL looks for input devices
# (plus GLOS_PRELOAD: see /etc/profile.d/glos_osd.sh)
LD_PRELOAD="/usr/lib/drastic-helpers/drastic_shim.so${GLOS_PRELOAD:+ $GLOS_PRELOAD}" ./drastic "$1" > /tmp/drastic.log 2>&1
rc=$?
kill $KEYS 2>/dev/null
exit $rc
