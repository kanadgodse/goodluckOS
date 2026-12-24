#!/bin/sh
# Run the stock system's standalone mupen64plus (Rice video) on goodluckOS.
# Installed to /home/player/mupen64plus by tools/k36-import-stock.sh.
D=/home/player/mupen64plus
C=/home/player/.config/mupen64plus
mkdir -p "$C/save" "$C/screenshot"
[ -f "$C/mupen64plus.cfg" ] || cp "$D/mupen64plus.cfg" "$C/"
# Select + R1/L1/Start/R2 -> the save, load, quit and fast-forward keys
LD_PRELOAD= drastic-keys --mupen64plus 2>/tmp/mupen64plus-keys.log & KEYS=$!
sleep 0.3
# The stock core is marked as needing an executable stack, which new glibc refuses by default.
GLIBC_TUNABLES=glibc.rtld.execstack=2 LD_LIBRARY_PATH="$D/lib" "$D/mupen64plus" --fullscreen \
    --corelib "$D/lib/libmupen64plus.so.2" --configdir "$C" --datadir "$D/data" --plugindir "$D/plugins" "$1"
RC=$?
[ -n "$KEYS" ] && kill "$KEYS" 2>/dev/null
exit $RC
