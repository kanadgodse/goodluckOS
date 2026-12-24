#!/bin/bash
# Bring over, from a Gaminja K36's own stock card, what goodluckOS doesn't ship:
#   DraStic (Nintendo DS) and its BIOS, the standalone mupen64plus (N64), the
#   Dreamcast, FBNeo-Plus and MAME 2010 cores, the BIOS files RetroArch needs, and the
#   stock theme's system pictures; add the K36's systems (games on the stock card in
#   TF1) to the launcher; and set the stock hotkeys in RetroArch (Select + R1/L1
#   save/load state, + Start exit, + R2 fast forward).
# Also downloads two cores the stock system doesn't have (PC Engine, Neo Geo Pocket)
# from the libretro buildbot, unless --no-download.
#
# Usage: tools/k36-import-stock.sh [--no-download] STOCK HOME
#   STOCK  the stock card (e.g. /dev/sdb) or a full image of it (e.g. stock.img)
#   HOME   goodluckOS's HOME partition, mounted on this PC (the FAT partition on
#          the goodluckOS card, or the console in MTP mode)
#
# Runs on Linux with udisks (udisksctl), as on most desktops. Everything is read-only
# on the stock card. Files it copies are for your own console only: don't share them.
set -euo pipefail

DOWNLOAD=1
[ "${1:-}" = "--no-download" ] && { DOWNLOAD=0; shift; }
[ $# -eq 2 ] || { sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
STOCK=$1 HOME_DIR=${2%/}
HERE=$(cd "$(dirname "$0")" && pwd)
[ -d "$HOME_DIR" ] && [ -w "$HOME_DIR" ] || { echo "Not a writable folder: $HOME_DIR" >&2; exit 1; }
[ -f "$HOME_DIR/apps.puppy" ] || echo "Note: no apps.puppy in $HOME_DIR; is it goodluckOS's HOME?" >&2

LOOP= MOUNTS=()
cleanup() {
    for d in "${MOUNTS[@]}"; do udisksctl unmount -b "$d" --no-user-interaction >/dev/null 2>&1 || true; done
    if [ -n "$LOOP" ]; then
        # the desktop may have mounted the image's other partitions when it appeared
        for d in $(lsblk -lnpo NAME "$LOOP" 2>/dev/null | tail -n +2); do
            [ -n "$(lsblk -no MOUNTPOINT "$d" 2>/dev/null)" ] && udisksctl unmount -b "$d" --no-user-interaction >/dev/null 2>&1
        done
        udisksctl loop-delete -b "$LOOP" --no-user-interaction >/dev/null 2>&1 || true
    fi
}
trap cleanup EXIT

if [ -b "$STOCK" ]; then
    DEV=$STOCK
else
    [ -f "$STOCK" ] || { echo "No such device or file: $STOCK" >&2; exit 1; }
    LOOP=$(udisksctl loop-setup -r -f "$STOCK" --no-user-interaction | sed -n 's/.* as \(\/dev\/loop[0-9]*\)\.$/\1/p')
    [ -n "$LOOP" ] || { echo "Could not attach $STOCK" >&2; exit 1; }
    DEV=$LOOP
    sleep 2   # let the partitions appear
fi

part() {   # partition of $DEV with GPT name $1
    lsblk -lnpo NAME,PARTLABEL "$DEV" | awk -v n="$1" '$2 == n { print $1; exit }'
}
mnt() {    # mount partition $1 read-only (or find where it already is) into $M
    M=$(lsblk -no MOUNTPOINT "$1" | head -1)
    if [ -z "$M" ]; then
        M=$(udisksctl mount -b "$1" -o ro --no-user-interaction | sed -n 's/^Mounted .* at \(.*\)$/\1/p')
        MOUNTS+=("$1")
    fi
    [ -n "$M" ] || { echo "Could not mount $1" >&2; exit 1; }
}

EMU=$(part emusystem) SHARE=$(part rootfs_data)
[ -n "$EMU" ] && [ -n "$SHARE" ] || { echo "$STOCK doesn't look like a K36 stock card (no emusystem/rootfs_data partitions)" >&2; exit 1; }
mnt "$EMU"; E=$M
mnt "$SHARE"; S=$M
echo "Stock system: $E"
echo "Stock share:  $S"

copy() {   # copy $1 to $2 if it exists, saying so
    if [ -e "$1" ]; then mkdir -p "$(dirname "$2")"; cp -r "$1" "$2"; echo "  + ${2#$HOME_DIR/}"
    else echo "  - not on the stock card: ${1#$E}"; fi
}

echo "DraStic:"
D=$HOME_DIR/drastic
copy "$E/usr/bin/drastic" "$D/drastic"
copy "$E/usr/share/drastic/game_database.xml" "$D/game_database.xml"
copy "$E/usr/share/drastic/usrcheat.dat" "$D/usrcheat.dat"
# the stock /usr/share/drastic/system can only be read by root: use a readable copy
for dir in "$S/system/configs/drastic/system" "$E/usr/share/advdrastic/system" "$E/usr/share/drastic/system"; do
    if [ -r "$dir/drastic_bios_arm7.bin" ] && [ -r "$dir/drastic_bios_arm9.bin" ]; then
        copy "$dir/drastic_bios_arm7.bin" "$D/system/drastic_bios_arm7.bin"
        copy "$dir/drastic_bios_arm9.bin" "$D/system/drastic_bios_arm9.bin"
        break
    fi
done
[ -f "$D/system/drastic_bios_arm7.bin" ] || echo "  ! no readable DS BIOS: DraStic will use its own (fewer games work)"
# its config comes from /usr/share/drastic-helpers on first launch

echo "Cores:"
# Dreamcast, and the arcade cores the stock system used: FBNeo-Plus for arcade/CPS/Neo Geo,
# MAME 2010 for its mame and mame2003 folders (sets like aladbl don't load in MAME 2003-Plus)
for c in flycast_xtreme fbneo-plus mame2010; do
    copy "$E/usr/lib/libretro/${c}_libretro.so" "$HOME_DIR/cores/${c}_libretro.so"
done
if [ $DOWNLOAD = 1 ]; then
    T=$(mktemp -d)
    for c in mednafen_pce_fast mednafen_ngp; do
        if curl -sSfL -m 300 -o "$T/$c.zip" "https://buildbot.libretro.com/nightly/linux/armhf/latest/${c}_libretro.so.zip" &&
           unzip -oq "$T/$c.zip" -d "$T"; then
            mkdir -p "$HOME_DIR/cores"; cp "$T/${c}_libretro.so" "$HOME_DIR/cores/"; echo "  + cores/${c}_libretro.so (buildbot)"
        else
            echo "  ! could not download $c"
        fi
    done
    rm -rf "$T"
fi

echo "Nintendo 64 (the stock system's standalone mupen64plus):"
N=$HOME_DIR/mupen64plus
if [ -e "$E/usr/bin/mupen64plus" ] && [ -e "$E/usr/lib/mupen64plus/mupen64plus-video-rice.so" ]; then
    mkdir -p "$N/lib" "$N/plugins" "$N/data"
    cp "$E/usr/bin/mupen64plus" "$N/"
    cp -L "$E/usr/lib/libmupen64plus.so.2.0.0" "$N/lib/libmupen64plus.so.2"
    # libraries it needs that goodluckOS doesn't have
    for l in libminizip.so.1 libspeexdsp.so.1 libsamplerate.so.0 libbz2.so.1.0 liblzma.so.5 libzstd.so.1; do
        cp -L "$E/usr/lib/$l" "$N/lib/"
    done
    for p in audio-sdl input-sdl rsp-hle video-rice; do cp "$E/usr/lib/mupen64plus/mupen64plus-$p.so" "$N/plugins/"; done
    cp -rL "$E/usr/share/mupen64plus/." "$N/data/" 2>/dev/null || true
    rm -f "$N/data/font.ttf"; cp -L "$E/usr/share/fonts/dejavu/DejaVuSans.ttf" "$N/data/font.ttf" 2>/dev/null || true
    cp "$HERE/k36/mupen64plus/launch.sh" "$HERE/k36/mupen64plus/mupen64plus.cfg" "$N/"
    echo "  + mupen64plus/ (Select + R1/L1 save/load state, Select + Start quits)"
else
    echo "  - no mupen64plus on the stock card"
fi

echo "PSP (PPSSPP's fonts and system files, and the stock system's speed settings):"
if [ -d "$E/usr/share/ppsspp/PPSSPP" ]; then
    # Without them the core draws no text in the PSP's system dialogs, so games seem to hang there.
    mkdir -p "$HOME_DIR/.config/retroarch/system" "$HOME_DIR/.config/retroarch/config/PPSSPP"
    cp -r "$E/usr/share/ppsspp/PPSSPP" "$HOME_DIR/.config/retroarch/system/"
    O="$HOME_DIR/.config/retroarch/config/PPSSPP/PPSSPP.opt"
    [ -f "$O" ] || cat > "$O" <<'OPT'
ppsspp_internal_resolution = "480x272"
ppsspp_frameskip = "1"
ppsspp_frameskiptype = "Number of frames"
ppsspp_auto_frameskip = "disabled"
ppsspp_software_skinning = "enabled"
ppsspp_cpu_core = "JIT"
ppsspp_fast_memory = "enabled"
ppsspp_inflight_frames = "Up to 2"
ppsspp_lazy_texture_caching = "enabled"
OPT
    echo "  + .config/retroarch/system/PPSSPP, config/PPSSPP/PPSSPP.opt"
else
    echo "  - no PPSSPP files on the stock card"
fi

echo "BIOS:"
B=$HOME_DIR/.config/retroarch/system
for f in bios_CD_E.bin bios_CD_J.bin bios_CD_U.bin scph1001.bin scph101.bin scph5500.bin scph5501.bin \
         scph5502.bin scph7001.bin syscard3.pce neogeo.zip dc/dc_boot.bin dc/dc_flash.bin; do
    [ -e "$S/bios/$f" ] && copy "$S/bios/$f" "$B/$f"
done

echo "Theme pictures:"
TH=$E/usr/share/emulationstation/themes/theme-arkos-carbon/art
THEMES=""
while IFS='|' read -r row key; do
    [ -f "$TH/background/$key.jpg" ] || continue
    mkdir -p "$HOME_DIR/themes/carbon/background" "$HOME_DIR/themes/carbon/logos"
    cp "$TH/background/$key.jpg" "$HOME_DIR/themes/carbon/background/"
    THEMES+=$'\n'"[THEME]"$'\n'"NAME=$row"$'\n'"BACKGROUND=/home/player/themes/carbon/background/$key.jpg"
    if [ -f "$TH/logos/$key.png" ]; then
        cp "$TH/logos/$key.png" "$HOME_DIR/themes/carbon/logos/"
        THEMES+=$'\n'"LOGO=/home/player/themes/carbon/logos/$key.png"
    fi
    THEMES+=$'\n'
done <<'MAP'
Favourites|auto-favorites
Game Boy (Color)|gbc
Game Boy Advance|gba
Nintendo Entertainment System|nes
Super Nintendo|snes
Sega Genesis|genesis
Sega Master System|mastersystem
Sega Game Gear|gamegear
Playstation|psx
PC Engine|pcengine
Neo Geo Pocket Color|ngpc
Arcade (FinalBurn Neo)|fbneo
Arcade (MAME 2010)|mame2003
Nintendo DS|nds
Nintendo 64|n64
Dreamcast|dreamcast
PSP|psp
Doom|doom
Sega CD|segacd
MAP
echo "  $(grep -c '^\[THEME\]' <<<"$THEMES") systems"

echo "RetroArch hotkeys:"
# The stock system's combos (as in the K36's manual), with Select as the hotkey button.
# The menu stays on FN (goodluckOS's gamepad profile); setting it here would replace that.
RA=$HOME_DIR/.config/retroarch/retroarch.cfg
if [ -f "$RA" ]; then
    [ -f "$RA.bak-k36" ] || cp "$RA" "$RA.bak-k36"
    set_ra() {   # set_ra KEY VALUE: replace the line, or add it
        if grep -q "^$1 = " "$RA"; then sed -i "s|^$1 = .*|$1 = \"$2\"|" "$RA"
        else echo "$1 = \"$2\"" >> "$RA"; fi
    }
    set_ra input_enable_hotkey_btn 8         # Select
    set_ra input_save_state_btn 5            # R1
    set_ra input_load_state_btn 4            # L1
    set_ra input_exit_emulator_btn 9         # Start
    set_ra input_toggle_fast_forward_btn 7   # R2
    set_ra input_rewind_btn 6                # L2 (rewind itself is off: turn it on in RetroArch's settings)
    echo "  Select + R1/L1 save/load state, + Start exits, + R2 fast forward, + L2 rewind (old config kept as retroarch.cfg.bak-k36)"
else
    echo "  - no .config/retroarch/retroarch.cfg in HOME: skipped"
fi

echo "Launcher:"
A=$HOME_DIR/apps.puppy
if grep -q "^# ---- Added for the Gaminja K36 ----" "$A" 2>/dev/null; then
    echo "  apps.puppy already has the K36 systems: left as it is"
else
    [ -f "$A" ] && cp "$A" "$A.bak-k36"
    { echo; cat "$HERE/k36/apps.puppy"; echo; echo "# ---- Stock theme pictures for each row ----"; printf '%s' "$THEMES"; } >> "$A"
    echo "  + K36 systems and theme pictures added to apps.puppy (old one kept as apps.puppy.bak-k36)"
fi
sync
echo "Done. Put the stock card in TF1 for its games, and restart the console."
