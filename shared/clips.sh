#!/bin/bash
# Makes the short videos and pictures the tests use: clips.sh <folder>. Needs ffmpeg. Nothing in them comes from anywhere else.
set -euo pipefail
mkdir -p "$1"; cd "$1"
ff() { ffmpeg -hide_banner -loglevel error -y "$@"; }
h264=(-c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p -vf "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p" -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv -movflags +faststart)
plain() { ff -f lavfi -i "color=$1:s=$2:r=30:d=2" "${h264[@]}" "$3"; }
plain 0xFF0000 1280x720 red.mp4; plain 0xFFFFFF 720x720 square.mp4; plain 0xFF0000 720x1280 tall.mp4; plain 0x008000 1280x720 green.mov; plain 0x008000 1280x720 green.mkv
ff -f lavfi -i "color=0x008000:s=640x720:r=30:d=2" -f lavfi -i "color=0x0000FF:s=640x720:r=30:d=2" -filter_complex "[0][1]hstack,scale=out_color_matrix=bt709:out_range=tv,format=yuv420p" -c:v libx264 -preset veryfast -crf 16 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv halves.mp4
ff -f lavfi -i "color=0x008000:s=1280x720:r=30:d=2" -vf "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p" -c:v libvpx-vp9 -b:v 1M -cpu-used 8 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv green.webm
ff -f lavfi -i "testsrc2=s=1920x1080:r=24:d=3" -f lavfi -i "sine=f=300:d=3" "${h264[@]}" -c:a aac -shortest moving.mp4
ff -f lavfi -i "color=0x0000FF:s=1600x900" -frames:v 1 blue.png
head -c 300000 /dev/urandom > broken.mp4
# something nicer to look at, for pictures of the window
nice() { ff -f lavfi -i "gradients=s=480x270:r=24:d=4:speed=0.02:type=$1:n=4:seed=$2:c0=$3:c1=$4:c2=$5:c3=$6" -vf "gblur=sigma=10,scale=1920:1080:flags=bicubic:out_color_matrix=bt709:out_range=tv,format=yuv420p" -c:v libx264 -preset veryfast -crf 20 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv "$7"; }
nice radial 7 0x1B2A49 0x3E6FA3 0xF2A65A 0x772F1A "Evening over the harbour.mp4" & nice spiral 3 0x0B3D2E 0x1F7A5C 0xA7D129 0x052A1F "Northern lights.mp4" & nice linear 11 0x2D1E4F 0x7A4E9F 0xF06C9B 0xF9C784 "Last light.mp4" & nice circular 5 0x04151F 0x183A37 0x2E8BC0 0xB1D4E0 "Deep water.mp4" & wait
ff -f lavfi -i "gradients=s=640x400:type=linear:n=3:seed=2:c0=0x20242B:c1=0x8A5A44:c2=0xE8C39E" -vf "gblur=sigma=15,scale=2560:1600:flags=bicubic" -frames:v 1 "A quiet morning in the hills above the long valley.jpg"
ls -la
