# Simple Timelapse

A tiny screen timelapse recorder for **Windows**. Press Rec and it saves a picture of your screen every few seconds. Press Stop and it turns them into an MP4 video.

![Simple Timelapse recording on the left, trimming the finished video on the right](screenshot.png)

> **Windows only.** Made for Windows 10 and 11 (64-bit). It does not run on macOS or Linux.

## Why this exists

I wanted a very simple timelapse app: choose how often to capture, press Rec, press Stop, get a video. I couldn't find one that worked that way, so I **vibecoded** it. It's a small personal tool, shared as is in case it's useful to you too.

## Features

- Records one screen, all of them, or a single app window, with a live preview
- Pause and resume at any time, and switch to another screen or window while paused
- Makes the MP4 automatically when you press Stop, with a progress bar
- Built-in player to watch the result and trim the start and end
- Choose the video size: original, 4K, Full HD, vertical, square or any other
- Follows the light or dark mode of Windows
- Keeps its own window out of the timelapse (Windows 10 version 2004 or later)
- One small `.exe`, nothing to install except ffmpeg

## Download

1. **Get the app.** Download `Timelapse.exe` from the [Releases page](https://github.com/gonzamoiguer/simple-timelapse/releases).
2. **Open `Timelapse.exe`.**
3. **Get ffmpeg**, the free tool the app uses to make the videos. If you don't have it, the app shows you how: download [this ZIP](https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip), open it, and copy `ffmpeg.exe` from its `bin` folder to the folder where `Timelapse.exe` is.

   Or, if you prefer the terminal:

   ```
   winget install Gyan.FFmpeg
   ```

   The app notices it by itself, no need to reopen it. Without ffmpeg you can still capture pictures, but the video isn't made.

Windows may show a "Windows protected your PC" warning because the app isn't signed. To open it anyway, click **More info**, then **Run anyway**. If you'd rather not, you can [build it yourself](#build-it-yourself).

## How to use it

1. Choose the **source** (a screen or a window) and the folder to **save to**.
2. Set **Every** (seconds between pictures) and **Playback** (video FPS). **1 h becomes** shows how much video an hour of work will give you. With the defaults, 2 seconds and 30 FPS, one hour becomes one minute.
3. Leave **Output** on "Original", or choose the size of the video. **Custom** lets you type the width and height; leave one empty to keep the shape of the picture. It can't be changed once you press Rec, because the pictures are saved in that size to take less space (smaller pictures are not enlarged).
4. Press **Rec**. The picture gets an orange frame while recording. The same button pauses and resumes; while paused you can choose another source.
5. Press **Stop** to make the video. It then opens in the player.
6. To trim it, drag the orange handles and press **Save trim**. This makes a new file and leaves the full video untouched.

Player shortcuts: `←` / `→` move one frame, `I` sets the start, `O` sets the end.

### Recording a single window

- The window is recorded even if other windows cover it. While it's minimized, no pictures are taken.
- If you resize the window, or switch to another source while paused, the "Original" size is that of the biggest picture. The others are scaled to fit, with black bars if needed.
- If the window is closed, the recording pauses so you can press Stop and make the video, or choose something else and resume.
- Menus and dialogs that open as separate windows may not appear. Protected video shows up black.

### Taking a screenshot of the app

The app hides its own window from screen captures, so it doesn't appear in your timelapses. To take a screenshot of it, close it and open it from a terminal like this:

```
.\Timelapse.exe --visible
```

### Where your files go

By default, everything is saved in `Videos\Timelapse`:

```
Timelapse\
├── timelapse_2026-12-27_11-02-14\          the captured pictures (JPG)
├── timelapse_2026-12-27_11-02-14.mp4       the full video
└── timelapse_2026-12-27_11-02-14_trim.mp4  the trimmed video, if you saved one
```

The app never deletes the pictures, so they add up over time. Once you're happy with a video, you can delete its picture folder yourself.

## Build it yourself

You need a MinGW-w64 compiler, which provides `gcc` and `windres`.

1. Install one, for example [WinLibs](https://winlibs.com/):

   ```
   winget install BrechtSanders.WinLibs.POSIX.UCRT
   ```

2. Open a **new** terminal, so it finds the compiler, and go to the folder with this code. You can get the code with `git clone https://github.com/gonzamoiguer/simple-timelapse.git` or with **Code > Download ZIP** on GitHub.
3. Run:

   ```
   .\build.bat
   ```

This creates `Timelapse.exe` in the same folder. You still need ffmpeg to use it, as explained in [Download](#download).

You may see the message `.rsrc merge failure: multiple non-default manifests`. You can ignore it if `Timelapse.exe` was created.

## What's in this repository

| File | What it is |
| --- | --- |
| `timelapse.c` | The whole app, in one C file (Win32 and GDI+) |
| `build.bat` | Builds `Timelapse.exe` |
| `app.rc`, `app.manifest`, `app.ico` | Icon and Windows settings built into the `.exe` |
| `screenshot.png` | The image above |

## License

[MIT](LICENSE). ffmpeg is a separate project with its own license and is not included here.
