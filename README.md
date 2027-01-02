# Backdrop

A very light live wallpaper app for Windows 11, with preview versions for macOS and Linux. It plays a video behind the
desktop icons and gets out of the way: when the desktop can't be seen it stops within a fraction of a second, and on
Windows the video process is gone after a minute.

It has a window with your library, Steam Workshop search, playlists, settings for each wallpaper and app rules, and it
makes lighter, screen-sized copies of large videos by itself. Scenes and web wallpapers are recorded once and then play
like any video. Closing the window ends it completely; the wallpaper plays on.

## Get it

Everything is on the [releases page](https://github.com/muknan/backdrop/releases/latest).

| Your system | File |
|---|---|
| Windows 11, also on ARM | `windows-setup.exe`, or `windows-x64.zip` to unpack anywhere |
| macOS 13.3 or later, Apple silicon and Intel | `macos.dmg` |
| Ubuntu 22.04 or later, Debian 12 or later, Linux Mint, Pop!_OS | `linux-amd64.deb`, `linux-arm64.deb` |
| Fedora, openSUSE Tumbleweed | `linux-x86_64.rpm`, `linux-aarch64.rpm` |
| Arch, Manjaro, EndeavourOS, CachyOS | `arch-x86_64.pkg.tar.zst` |
| Another Linux | `linux-x86_64.tar.gz`, `linux-aarch64.tar.gz`: unpack it and run `./install.sh` |

Backdrop isn't signed with a paid certificate, so the first start needs one more step:

- **Windows** may say that it protected your PC: **More info**, then **Run anyway**.
- **macOS** refuses at first. Open **System Settings > Privacy & Security**, scroll down and choose **Open Anyway**.
- **Linux**: install the file with your package manager, which also fetches what it needs, for example
  `sudo apt install ./Backdrop-*-linux-amd64.deb`, `sudo dnf install ./Backdrop-*-linux-x86_64.rpm` or
  `sudo pacman -U Backdrop-*.pkg.tar.zst`. Fedora and openSUSE come with few video codecs: if Backdrop says that a video
  can't be played, add them from [RPM Fusion](https://rpmfusion.org) or [Packman](https://en.opensuse.org/Additional_package_repositories#Packman).

## What works where

| | Windows 11 | macOS | Linux |
|---|---|---|---|
| Videos and pictures, looks, playlists, app rules, sound | yes | yes | yes |
| Stops while the desktop is covered | yes | yes | yes, but not on GNOME with Wayland |
| Scenes and web wallpapers | with Wallpaper Engine | no | no |
| Searching the Steam Workshop | yes | no | yes, for video wallpapers |
| Shortcuts that work everywhere | yes | yes | in your desktop's own keyboard settings |
| Icon by the clock | yes | yes | where the desktop has a place for one |
| Lighter copies, desktop icons, pointer, lock screen | yes | no | no |

The macOS and Linux versions are young. They are tested automatically on real desktops (see [Building](#building)), but
not yet by many people. On Linux desktops that draw icons on the desktop, such as KDE, XFCE, Cinnamon and MATE, the
wallpaper can lie over the icons.

## What it costs

Measured on a 2560 x 1600 laptop with the same 24 fps video.

| | Processor (one core) | Video decoder | Video scaler | Graphics memory | App memory |
|---|---|---|---|---|---|
| Wallpaper Engine, 4K file | 7.6% | 16-19% | 22% | 550 MB or more | 425 MB |
| Backdrop, 4K file | 3.1% | 19% | 0% | 274 MB | 173 MB |
| Backdrop, video at the screen's own size | 2.3% | 6.5% | 0% | 92 MB | 110 MB |
| Backdrop, desktop covered | 0% | 0% | 0% | 92 MB | 110 MB |
| Backdrop, covered for a minute, or locked | 0% | 0% | 0% | 0 MB | 2 MB, and a 16 MB still picture |

Decoding 4K for a smaller screen is most of the cost, so a video at the screen's own size is worth having.

## Using it

Open it. Its window shows your library, and afterwards it sits by the clock. This describes the Windows version; the others
leave out what the table above says.

- **Library** has what Wallpaper Engine has already downloaded, if it is installed, and any video or picture you add or
  drop on the window. Files are only read, never changed. Click one and it is your wallpaper.
- **Scenes and web wallpapers** are drawn by Wallpaper Engine, so it has to be installed. The first time you choose one,
  Backdrop starts a private copy of it out of sight for about a minute and records a seamless loop. Until then a still
  picture shows. A recording is silent and doesn't react to the mouse or to music. Options the artist added, such as
  colours, can be changed, and then it is recorded again.
- **Discover** searches the Steam Workshop. It needs a free Steam Web API key of your own, which Windows keeps encrypted
  on your PC. Getting and removing wallpapers goes through Steam, which has to be running.
- **Playlists** change the wallpaper by themselves: every few minutes, daily, when you sign in, or only when you press
  Next. Shuffled ones don't repeat until all have played. A playlist can have its own hours, such as 7 PM to 7 AM. The
  ones made in Wallpaper Engine come along the first time.
- **The icon by the clock** opens a small panel with Previous, Pause and Next. Double-click it for the window, right-click
  it for the playlists, Turn off and Exit. Turned off, the normal desktop picture is back.
- **Settings > Desktop** can hide the desktop icons, or let them fade away after a few seconds and bring them back when
  you move the mouse or click the desktop. The mouse pointer can go too, while the mouse rests or while you type. It can
  also give Windows the wallpaper's colour and put the same picture on the lock screen. All of it starts switched off,
  and your own colour and picture come back when you switch it off again.
- **Fading icons** stay while you use them: while a button is held, a name is typed or the desktop's menu is open. For
  that, Backdrop looks whether a mouse button or an arrow key was pressed while the desktop can be seen, and any other
  key only while the desktop itself is in front.
- **Hiding the pointer** is Windows' own doing, so it works in every app and comes back with the first movement or
  click. Games and other full screen apps are left alone. To notice typing, Backdrop hears that a key was pressed, only
  while that switch is on and the pointer can be seen. In both cases, which key it was is never kept or written down.

It can also be told what to do from a script:

```powershell
Backdrop.exe play "D:\Videos\rain.mp4"
Backdrop.exe playlist Evening
Backdrop.exe next             # prev, pause, resume, toggle, off, on, exit
Backdrop.exe set look warm    # cool, vivid, soft, night, faded, mono, or steps such as "brightness(1.1) saturate(.8)"
Backdrop.exe set fit all      # fill, all, stretch
Backdrop.exe set zoom 120     # also: x, y, flip, speed, vol
Backdrop.exe set enter "slide 400"   # fade, slide, none, with a length in ms
```

On Linux the same words follow `backdrop`, and there is `state` and `report` besides. On macOS the program is
`/Applications/Backdrop.app/Contents/MacOS/Backdrop`.

Its settings and log are in `%LOCALAPPDATA%\Backdrop`, in `~/Library/Application Support/Backdrop` or in
`~/.local/share/backdrop`.

## How it works

On Windows it is five programs, and only the first is always there:

- **Backdrop.exe** holds no video code. Windows tells it when windows open, move, close or go full screen,
  when the PC locks, sleeps or changes screens, and it decides whether anyone can see the desktop. It starts and ends the
  players and keeps a still picture on the desktop while none runs.
- **Backdrop Player.exe** plays one video on one screen, then ends. The graphics chip decodes it, and one shader pass places
  it and applies the colours. A new wallpaper is a new process that fades in above the old one, so a broken file never takes
  down the one that is showing, and all memory comes back.
- **Backdrop Copier.exe** makes the lighter copies, the recordings and the library's small pictures, then ends.
- **Backdrop Panel.exe** is the small panel by the clock. It opens in about a tenth of a second and ends when it closes.
- **Backdrop Window.exe** is the window. It uses the WebView2 that comes with Windows and only runs while it is open.

On macOS it is one program: the system's own player draws the video in a window just above the desktop picture. On Linux
there is one for the wallpaper, which plays with mpv's library and sits in the desktop's background layer, and one for the
window, which ends when you close it. What plays and when is decided by the same code on both, in `shared`, and the window
shows the same pages everywhere, from `ui`.

## Building

### Windows

Needs the Visual Studio 2022 C++ build tools with a Windows 11 SDK, and PowerShell 7.

```powershell
./build.ps1
./test.ps1 -A one.mp4 -B other.mp4 -Sound with-sound.mp4
```

The programs land in `out`. The tests run the real programs against a pretend desktop placed off screen: covering,
crashing, locking, an Explorer restart, two screens, switching quickly, broken files, recording, playlists and their
hours, icons, the pointer, the panel, and memory over time. They never touch the real icons or the real pointer.
`tools/pack.ps1` makes the zip and, with Inno Setup 6, the installer.

### macOS and Linux

```sh
python3 shared/icons.py icons            # the icon font, from Microsoft's Fluent System Icons; needs fonttools and brotli
python3 shared/pages.py pages icons
bash mac/build.sh pages out              # needs Xcode's command line tools and Pillow
bash linux/build.sh pages out            # needs the development files named in it, and Pillow
bash linux/package.sh out packages       # needs nfpm
```

`.github/workflows/build.yml` does all of this on every push. It also installs the packages on several systems, drives the
real program there with `shared/try.py`, and looks at the colours on the screen.

## Not done yet

- A different wallpaper on each screen: a second screen shows the same one
- Sound in recorded scenes

Backdrop isn't connected to Wallpaper Engine, Valve, Microsoft or Apple. The icons on macOS and Linux are Microsoft's
[Fluent System Icons](https://github.com/microsoft/fluentui-system-icons), under the MIT licence.
