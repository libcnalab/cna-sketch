#!/bin/bash
# SPDX-License-Identifier: MIT
# Runs CNA Sketch in an X server of its own, away from the user's desktop, plays a script of mouse and keyboard and
# takes pictures: for checking by eye what tests cannot see. Its configuration is in <directory>.
#
# usage: tools/run_in_window.sh <directory> [model.csk] < script
#
# The script has one command a line: `shot` takes a picture (<directory>/shot-0.png and so on), `sleep 0.5` waits,
# `drag x1 y1 x2 y2 [button]` drags in steps, everything else goes to xdotool (`mousemove 100 50`, `click 1`,
# `type 2000,1000`, `key ctrl+n`). Lines with # are comments. SCREEN=1280x800 is the size of the screen.
# Needs xvfb-run, xdotool, import (ImageMagick), and cc with the headers of Xlib for small_wm.c.
set -u
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
[ $# -ge 1 ] || { sed -n '3,13p' "$0"; exit 2; }
mkdir -p "$1" && OUT=$(cd "$1" && pwd)
MODEL=${2:-}
[ -n "$MODEL" ] && MODEL=$(realpath "$MODEL")
SCRIPT=$(cat)
PROGRAM=${PROGRAM:-$root/build/cna-sketch}
export OUT MODEL SCRIPT PROGRAM
export WM=$root/build/small_wm
[ "$WM" -nt "$root/tools/small_wm.c" ] || cc -O1 -Wall -o "$WM" "$root/tools/small_wm.c" -lX11 || exit 1
export XDG_CONFIG_HOME=$OUT/config SDL_VIDEO_DRIVER=x11 SDL_AUDIODRIVER=dummy CNA_GRAPHICS_RENDERER=OPENGLES3
unset WAYLAND_DISPLAY
rm -f "$OUT"/shot-*.png
xvfb-run -a -s "-screen 0 ${SCREEN:-1280x800}x24" bash -c '
"$WM" & manager=$!; sleep 0.2
"$PROGRAM" ${MODEL:+"$MODEL"} > "$OUT/log" 2>&1 & program=$!
for i in $(seq 100); do window=$(xdotool search --onlyvisible --pid $program 2>/dev/null | head -1); [ -n "$window" ] && break; sleep 0.1; done
# It puts itself in the middle until the model is open, which takes its time on a busy computer.
name=$(basename "${MODEL%.csk}"); [ -n "$MODEL" ] || name=" - CNA Sketch"
for i in $(seq 200); do case "$(xdotool getwindowname "$window")" in *"$name"*) break ;; esac; sleep 0.1; done
sleep 1.5
size=$(echo "${SCREEN:-1280x800}" | tr x " ")
still=0
for i in $(seq 30); do
    [ $still -gt 0 ] || xdotool windowmove "$window" 0 0 windowsize "$window" $size
    sleep 0.5
    eval "$(xdotool getwindowgeometry --shell "$window" | grep -E "^(X|Y|WIDTH|HEIGHT)=")"
    # Where it was moved to once it may leave again.
    if [ "$X $Y $WIDTH $HEIGHT" = "0 0 $size" ]; then still=$((still + 1)); else still=0; fi
    [ $still -ge 4 ] && break
done
[ "$X $Y $WIDTH $HEIGHT" = "0 0 $size" ] || echo "the window is at $X $Y, $WIDTH x $HEIGHT"
xdotool windowfocus "$window"; sleep 0.4; n=0
while IFS= read -r line; do
    case "$line" in
        ""|"#"*) ;;
        shot) sleep 0.3; import -window root "$OUT/shot-$n.png"; n=$((n + 1)) ;;
        sleep*) $line ;;
        type*) xdotool type --delay 30 -- "${line#type }"; sleep 0.15 ;;
        drag*) set -- $line; b=${6:-1}; xdotool mousemove $2 $3; sleep 0.1; xdotool mousedown $b; sleep 0.05
               for k in $(seq 1 12); do xdotool mousemove $(($2 + ($4 - $2) * k / 12)) $(($3 + ($5 - $3) * k / 12)); sleep 0.02; done
               sleep 0.1; xdotool mouseup $b; sleep 0.15 ;;
        *) xdotool $line; sleep 0.15 ;;
    esac
done <<< "$SCRIPT"
if kill -0 $program 2>/dev/null; then echo running; kill $program; wait $program 2>/dev/null; else wait $program; echo "ended with $?"; fi
kill $manager'
grep -v INFO "$OUT/log" | tail -"${LOG_LINES:-15}" | cut -c1-300
