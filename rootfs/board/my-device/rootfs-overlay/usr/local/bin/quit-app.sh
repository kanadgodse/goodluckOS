#!/bin/sh
# Select+Start: close the running app, whatever it is.
# First give it 1.5 s to quit by itself: RetroArch, mupen64plus and DraStic bind
# this combo and write the game's saves on the way out. Then ask it to stop
# (SIGTERM), and if it's still there 3 s later, kill it.
APP=/sys/fs/cgroup/appd/app
LOCK=/run/quit-app.lock

mkdir "$LOCK" 2>/dev/null || exit 0     # a second press while this runs
trap 'rmdir "$LOCK"' EXIT

still_there() { read -r _ <"$APP/cgroup.procs" 2>/dev/null; }
still_there || exit 0                   # no app running

sleep 1.5
still_there || exit 0
/usr/local/bin/appctl stop-application
for _ in 1 2 3 4 5 6; do
    sleep 0.5
    still_there || exit 0
done
/usr/local/bin/appctl kill-application
