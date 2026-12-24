# On-screen volume/brightness bars and the FN+Up stats line in apps (see glos-osd.so).
# Only for the player user, whose login shell appctl uses to start the launcher and apps.
# GLOS_PRELOAD carries it through launch scripts: /bin/sh is setuid busybox, so glibc drops
# LD_PRELOAD when a script starts, and the scripts set it again from GLOS_PRELOAD.
if [ "$(id -u)" = 1000 ] && [ -f /usr/lib/glos-osd.so ]; then
    export GLOS_PRELOAD="/usr/lib/glos-osd.so"
    export LD_PRELOAD="$GLOS_PRELOAD${LD_PRELOAD:+ $LD_PRELOAD}"
fi
