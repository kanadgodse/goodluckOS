#!/bin/sh
# Set the clock from the internet and save it in the RTC, which keeps time while the
# console is off (the kernel reads it back at boot). Run by usb0.script when a PC or phone
# shares its internet over USB. Uses NTP when busybox has ntpd, else the Date header of a
# web server (to the second, which is plenty for save files).
mkdir /run/timesync.lock 2>/dev/null || exit 0
trap 'rmdir /run/timesync.lock' EXIT

ok=
for try in 1 2 3; do
    if busybox --list | grep -qx ntpd; then
        busybox ntpd -n -q -p pool.ntp.org >/dev/null 2>&1 && { ok=ntp; break; }
    fi
    d=$(wget -S --spider -T 10 http://www.google.com 2>&1 | sed -n 's/^ *[Dd]ate: *//p' | head -1)
    [ -n "$d" ] && date -u -D '%a, %d %b %Y %H:%M:%S GMT' -s "$d" >/dev/null 2>&1 && { ok=http; break; }
    sleep 10
done
[ -n "$ok" ] || { logger -t timesync "no time source answered"; exit 1; }
hwclock -w -u
logger -t timesync "clock set from $ok: $(date)"
