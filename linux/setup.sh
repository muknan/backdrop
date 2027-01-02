#!/bin/bash
# Turns an empty container into a small desktop with the finished package on it, for linux/try.sh: setup.sh <desktop> <packages>. Needs root.
set -euo pipefail
kind=$1 from=$(cd "$2" && pwd); . /etc/os-release; useradd -m he 2>/dev/null || true
case $ID in
  ubuntu | debian)
    export DEBIAN_FRONTEND=noninteractive; echo 'Acquire::http::Timeout "15"; Acquire::Retries "3";' >/etc/apt/apt.conf.d/99wait; apt-get update -qq
    declare -A more=([sway]="sway grim foot" [gnome]="gnome-shell xwayland xterm x11-utils python3-dbusmock" [kde]="kactivitymanagerd procps plasma-workspace kwin-wayland xvfb x11-utils imagemagick foot" [xfce]="xfwm4 xfdesktop4 xvfb x11-utils imagemagick xterm" [cinnamon]="python3-dbusmock cinnamon xvfb x11-utils imagemagick xterm" [mate]="marco caja mate-desktop-environment-core xvfb x11-utils imagemagick xterm" [openbox]="openbox xvfb x11-utils imagemagick xterm")
    # shellcheck disable=SC2086
    apt-get install -y -qq "$from"/*-"$(dpkg --print-architecture)".deb dbus dbus-x11 python3 python3-pil fonts-inter fonts-noto-core adwaita-icon-theme libgl1-mesa-dri ${more[$kind]} >/tmp/setup.txt 2>&1 || { tail -40 /tmp/setup.txt; exit 1; } ;;
  fedora)
    declare -A more=([sway]="sway grim foot" [gnome]="gnome-shell xorg-x11-server-Xwayland xterm xdpyinfo python3-dbusmock" [kde]="kactivitymanagerd procps-ng plasma-workspace plasma-desktop kwin xorg-x11-server-Xvfb xdpyinfo ImageMagick foot" [xfce]="xfwm4 xfdesktop xorg-x11-server-Xvfb xdpyinfo ImageMagick xterm")
    # shellcheck disable=SC2086
    dnf install -y "$from"/*-x86_64.rpm dbus-daemon python3 python3-pillow mesa-dri-drivers util-linux google-noto-sans-fonts ${more[$kind]} >/tmp/setup.txt 2>&1 || { tail -40 /tmp/setup.txt; exit 1; } ;;
  opensuse*)
    declare -A more=([sway]="sway grim foot" [kde]="plasma6-workspace plasma6-desktop kwin6 xorg-x11-server-Xvfb xdpyinfo ImageMagick foot" [xfce]="xfwm4 xfdesktop xorg-x11-server-Xvfb xdpyinfo ImageMagick xterm")
    # shellcheck disable=SC2086
    # the decoder it comes with can't do every H.264 video; its users add this source for that, and so does the README
    zypper -n addrepo -cfp 90 https://ftp.gwdg.de/pub/linux/misc/packman/suse/openSUSE_Tumbleweed/Essentials/ packman >/dev/null; zypper -n --gpg-auto-import-keys refresh >/dev/null
    zypper -n --no-gpg-checks install "$from"/*-x86_64.rpm dbus-1-daemon python3 python3-Pillow Mesa-dri util-linux noto-sans-fonts ${more[$kind]} >/tmp/setup.txt 2>&1 || { tail -40 /tmp/setup.txt; exit 1; }
    zypper -n --no-gpg-checks dist-upgrade --from packman --allow-vendor-change >>/tmp/setup.txt 2>&1; zypper -n --no-gpg-checks install --from packman gstreamer-plugins-libav >>/tmp/setup.txt 2>&1; rpm -qa --qf '%{NAME} %{VENDOR}\n' | grep -i packman | head -20 ;;
  arch)
    declare -A more=([sway]="sway grim foot" [gnome]="gnome-shell xorg-xwayland xterm xorg-xdpyinfo python-dbusmock" [kde]="kactivitymanagerd procps-ng plasma-workspace plasma-desktop kwin xorg-server-xvfb xorg-xdpyinfo imagemagick foot")
    # shellcheck disable=SC2086
    { pacman -Syu --noconfirm && pacman -S --noconfirm python python-pillow mesa noto-fonts ${more[$kind]} && pacman -U --noconfirm "$from"/*.pkg.tar.zst; } >/tmp/setup.txt 2>&1 || { tail -40 /tmp/setup.txt; exit 1; } ;;
  *) echo "which system is this?"; exit 2 ;;
esac
echo "$PRETTY_NAME"; backdrop --version; ldd /usr/lib/backdrop/backdrop /usr/lib/backdrop/backdrop-window | grep 'not found' && exit 1; mkdir -p /tmp/.X11-unix; chmod 1777 /tmp/.X11-unix
# the system's own message bus, and a stand-in for the part that knows who is signed in: GNOME and Cinnamon don't start without
mkdir -p /run/dbus; [ -e /run/dbus/system_bus_socket ] || dbus-daemon --system --fork; if python3 -c 'import dbusmock' 2>/dev/null; then setsid python3 -m dbusmock --template logind >/tmp/logind.txt 2>&1 </dev/null & sleep 2; cat /tmp/logind.txt; fi
# the picture loaders of newer systems run in a box of their own, which Ubuntu's kernel refuses to programs it doesn't know
sysctl -w kernel.apparmor_restrict_unprivileged_userns=0 2>/dev/null || true
