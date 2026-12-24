#!/bin/sh
# FN+Up: show or hide the stats line (FPS, CPU, GPU clock, RAM, SoC temperature) that
# glos-osd.so draws in the top-left corner of games.
umask 022   # games run as player and must be able to see it
F=/dev/shm/glos-stats
if [ -e "$F" ]; then rm -f "$F"; else touch "$F"; fi
