# Simple Timelapse

A tiny screen timelapse recorder for **Windows**. Press Start and it saves a picture of your screen every few seconds. Press Stop and it turns them into an MP4 video.

![Simple Timelapse recording on the left, trimming the finished video on the right](screenshot.png)

*Illustration of the app: its window hides itself from screen captures, so it can't be screenshotted normally.*

> **Windows only.** Made for Windows 10 and 11 (64-bit). It does not run on macOS or Linux.

## Why this exists

I wanted a very simple timelapse app: choose how often to capture, press Start, press Stop, get a video. I couldn't find one that worked that way, so I **vibecoded** it. It's a small personal tool, shared as is in case it's useful to you too.

## Features

- Records one screen, all of them, or a single app window, with a live preview
- Pause and resume at any time
- Makes the MP4 automatically when you press Stop
- Built-in player to watch the result and trim the start and end
- Keeps its own window out of the timelapse (Windows 10 version 2004 or later)
- One small `.exe`, nothing to install except ffmpeg

## Download

1. **Get the app.** Download `Timelapse.exe` from the [Releases page](https://github.com/gonzamoiguer/simple-timelapse/releases).
2. **Get ffmpeg**, which the app uses to make the videos. Open a terminal and run:

   ```
   winget install Gyan.FFmpeg
   ```

   Or put a copy of `ffmpeg.exe` in the same folder as `Timelapse.exe`.
3. **Open `Timelapse.exe`.** If it was already open when you installed ffmpeg, reopen it.

Windows may show a "Windows protected your PC" warning because the app isn't signed. To open it anyway, click **More info**, then **Run anyway**. If you'd rather not, you can [build it yourself](#build-it-yourself).

## How to use it

1. Choose what to **record** (a screen or a window) and the **folder** to save in.
2. Set **Capture every** (seconds between pictures) and **Video FPS** (playback speed). The app shows how much video an hour of work will give you. With the defaults, 2 seconds and 30 FPS, one hour becomes one minute.
3. Press **Start**. The same button pauses and resumes.
4. Press **Stop** to make the video. It then opens in the player.
5. To trim it, drag the blue handles and press **Save trimmed**. This makes a new file and leaves the full video untouched.

Player shortcuts: `←` / `→` move one frame, `I` sets the start, `O` sets the end.

### Recording a single window

- The window is recorded even if other windows cover it. While it's minimized, no pictures are taken.
- The video keeps the size the window had when you pressed Start. If you resize it later, the picture is scaled to fit, with black bars if needed.
- If the window is closed, the recording pauses so you can press Stop and make the video.
- Menus and dialogs that open as separate windows may not appear. Protected video shows up black.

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
