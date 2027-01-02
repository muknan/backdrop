#!/bin/bash
# Starts a desktop that nobody sees and drives the installed program on it: linux/try.sh <desktop> <clips> <pictures> [program]
# desktop: sway, labwc, gnome, kde, xfce, cinnamon, mate, openbox
set -uo pipefail
kind=$1 clips=$2 out=$3 program=${4:-backdrop}; here=$(cd "$(dirname "$0")/.." && pwd); mkdir -p "$out"
if [ -z "${BD_IN:-}" ]; then BD_IN=1 exec dbus-run-session -- bash "$0" "$@"; fi          # a message bus of its own, and everything ends with it
XDG_RUNTIME_DIR=$(mktemp -d); export XDG_RUNTIME_DIR LIBGL_ALWAYS_SOFTWARE=1 NO_AT_BRIDGE=1 BACKDROP_MPV=all=warn QT_FORCE_STDERR_LOGGING=1 LC_ALL=C.UTF-8; chmod 700 "$XDG_RUNTIME_DIR"; unset WAYLAND_DISPLAY DISPLAY
size=1600x900 extra="" cover="" shot=""; started=(); run() { "$@" >>"$out/desktop.txt" 2>&1 & started+=($!); }; trap 'kill "${started[@]}" 2>/dev/null' EXIT
waits() { for _ in $(seq 150); do eval "$1" >/dev/null 2>&1 && return 0; sleep .2; done; echo "never came: $1"; tail -60 "$out/desktop.txt"; exit 1; }
xserver() { run Xvfb :77 -screen 0 ${size}x24 +extension GLX +extension RANDR -nolisten tcp; export DISPLAY=:77; waits "xdpyinfo"; shot="import -window root {}"; }
case $kind in
  sway) printf 'output * resolution %s\nxwayland disable\ndefault_border none\n' $size >"$XDG_RUNTIME_DIR/conf"; export WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman XDG_CURRENT_DESKTOP=sway; run sway -c "$XDG_RUNTIME_DIR/conf"; waits 'ls $XDG_RUNTIME_DIR/wayland-? $XDG_RUNTIME_DIR/sway-ipc.*'
    export WAYLAND_DISPLAY; WAYLAND_DISPLAY=$(basename "$(ls "$XDG_RUNTIME_DIR"/wayland-? | head -1)"); SWAYSOCK=$(ls "$XDG_RUNTIME_DIR"/sway-ipc.* | head -1); export SWAYSOCK; shot="grim {}"; cover="foot --fullscreen sleep 600"; extra=sway ;;
  gnome) export XDG_CURRENT_DESKTOP=GNOME XDG_SESSION_TYPE=wayland; run gnome-shell --headless --unsafe-mode --wayland --virtual-monitor $size; waits 'ls $XDG_RUNTIME_DIR/wayland-?'; waits 'gdbus call --session --dest org.gnome.Shell --object-path /org/gnome/Shell --method org.gnome.Shell.Eval "1" | grep true'
    export WAYLAND_DISPLAY; WAYLAND_DISPLAY=$(basename "$(ls "$XDG_RUNTIME_DIR"/wayland-? | head -1)"); DISPLAY=$(sed -n 's/.*Using public X11 display \(:[0-9]*\).*/\1/p' "$out/desktop.txt" | head -1); export DISPLAY; XAUTHORITY=$(ls "$XDG_RUNTIME_DIR"/.mutter-Xwaylandauth* 2>/dev/null | head -1); export XAUTHORITY
    ask() { gdbus call --session --dest org.gnome.Shell --object-path /org/gnome/Shell --method org.gnome.Shell.Eval "$1"; }; waits 'ask "Main.layoutManager._startingUp" | grep "false"'; waits 'ask "Main.welcomeDialog?.close(); Main.overview.hide(); Main.overview.visible" | grep "false"'; sleep 2; shot="gdbus call --session --dest org.gnome.Shell.Screenshot --object-path /org/gnome/Shell/Screenshot --method org.gnome.Shell.Screenshot.Screenshot false false {}" ;;
  kde) xserver; export XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true XDG_SESSION_TYPE=wayland QT_QPA_PLATFORM=wayland; run env QT_QPA_PLATFORM= kwin_wayland --x11-display :77 --width 1600 --height 900 --xwayland; waits 'ls $XDG_RUNTIME_DIR/wayland-?'; export WAYLAND_DISPLAY; WAYLAND_DISPLAY=$(basename "$(ls "$XDG_RUNTIME_DIR"/wayland-? | head -1)"); sleep 2; run plasmashell; sleep 12; pgrep -u "$(id -u)" kwin_wayland >/dev/null || { echo "kwin ended"; tail -40 "$out/desktop.txt"; exit 1; }
    shot="DISPLAY=:77 import -window root {}"; cover="foot --fullscreen sleep 600" ;;
  xfce) xserver; export XDG_CURRENT_DESKTOP=XFCE; run xfwm4; sleep 1; run xfdesktop; sleep 3; cover="xterm -fullscreen -e sleep 600" ;;
  cinnamon) xserver; export XDG_CURRENT_DESKTOP=X-Cinnamon XDG_SESSION_TYPE=x11; run cinnamon; waits "xprop -root _NET_SUPPORTING_WM_CHECK | grep window"; sleep 8; cover="xterm -fullscreen -e sleep 600" ;;
  mate) xserver; export XDG_CURRENT_DESKTOP=MATE; run marco; sleep 1; run caja -n --force-desktop; sleep 4; cover="xterm -fullscreen -e sleep 600" ;;
  openbox) xserver; export XDG_CURRENT_DESKTOP=openbox; run openbox; sleep 1; cover="xterm -fullscreen -e sleep 600" ;;
  *) echo "which desktop?"; exit 2 ;;
esac
[ -n "$cover" ] && ! command -v "${cover%% *}" >/dev/null && cover=""
python3 "$here/shared/try.py" "$program" "$clips" "$out" --shot "$shot" ${cover:+--cover "$cover"} --extra "$extra"; code=$?
[ $code = 0 ] || tail -40 "$out/desktop.txt"; exit $code
