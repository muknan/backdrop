# Backdrop

A very light live wallpaper app for Windows 11. It plays a video behind the desktop icons and gets out of the way: when
the desktop can't be seen it stops within a fraction of a second, and after a minute the video process is gone.

It has a window with your library, playlists, settings for each wallpaper and app rules, and it makes lighter,
screen-sized copies of large videos by itself. Closing the window ends it completely; the wallpaper plays on.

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

Run `Backdrop.exe`. Its window opens, and afterwards it sits by the clock.

- **Library** has the videos Wallpaper Engine has already downloaded, if it is installed, and any video or picture you add
  or drop on the window. Files are only read, never changed. Click one and it is your wallpaper.
- **Playlists** change the wallpaper by themselves: every few minutes, daily, when you sign in, or only when you press
  Next. Shuffled ones don't repeat until all have played. A playlist can have its own hours, such as 7 PM to 7 AM. The
  ones made in Wallpaper Engine come along the first time.
- **The icon by the clock** has Pause, Next, Previous, the playlists, Turn off and Exit. Turned off, the normal desktop
  picture is back.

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

Its settings and log are in `%LOCALAPPDATA%\Backdrop`.

## How it works

Four programs:

- **Backdrop.exe** is always on and holds no video code. Windows tells it when windows open, move, close or go full screen,
  when the PC locks, sleeps or changes screens, and it decides whether anyone can see the desktop. It starts and ends the
  players and keeps a still picture on the desktop while none runs.
- **Backdrop Player.exe** plays one video on one screen, then ends. The graphics chip decodes it, and one shader pass places
  it and applies the colours. A new wallpaper is a new process that fades in above the old one, so a broken file never takes
  down the one that is showing, and all memory comes back.
- **Backdrop Copier.exe** makes the lighter copies and the library's small pictures, then ends.
- **Backdrop Window.exe** is the window. It uses the WebView2 that comes with Windows and only runs while it is open.

## Building

Needs the Visual Studio 2022 C++ build tools with a Windows 11 SDK, and PowerShell 7.

```powershell
./build.ps1
./test.ps1 -A one.mp4 -B other.mp4 -Sound with-sound.mp4
```

The programs land in `out`. The tests run both real programs against a pretend desktop placed off screen: covering,
crashing, locking, an Explorer restart, two screens, switching quickly, broken files, playlists and their hours, and
memory over time.

## Not done yet

- Workshop search
- Scenes and web wallpapers
- A different wallpaper on each screen

Backdrop isn't connected to Wallpaper Engine or Valve.
