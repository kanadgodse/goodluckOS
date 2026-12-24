#!/bin/sh
# FN+Up: show or hide Mesa's HUD (FPS and CPU, see /etc/profile.d/gallium_hud.sh)
# in the running app, or in the launcher when no app is running.
# Mesa toggles it on signal 34, which kills a process that doesn't handle it, so
# it goes only to the processes that have a handler for it (bit 33 of SigCgt).
CG=/sys/fs/cgroup/appd
G=$CG/app
read -r _ <"$G/cgroup.procs" 2>/dev/null || G=$CG/launcher
for pid in $(cat "$G/cgroup.procs" 2>/dev/null); do
    m=$(sed -n 's/^SigCgt:[[:space:]]*//p' "/proc/$pid/status" 2>/dev/null)
    [ -n "$m" ] || continue
    high=$((0x${m%????????}))
    [ $((high & 2)) -ne 0 ] && kill -34 "$pid" 2>/dev/null
done
