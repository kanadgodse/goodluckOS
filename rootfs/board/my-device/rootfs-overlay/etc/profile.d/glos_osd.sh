# On-screen volume and brightness bars in apps (see glos-osd.so). Only for the
# player user, whose login shell appctl uses to start the launcher and apps.
[ "$(id -u)" = 1000 ] && [ -f /usr/lib/glos-osd.so ] && export LD_PRELOAD="/usr/lib/glos-osd.so${LD_PRELOAD:+ $LD_PRELOAD}"
