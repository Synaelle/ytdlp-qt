<p align="center">
  <img src="icon.png" width="128" alt="ytdlp-qt icon">
</p>

<h1 align="center">ytdlp-qt</h1>

<p align="center">A small Qt app that queues music and video downloads for yt-dlp.</p>

## Install

Download the file for your system from the [latest release](https://github.com/Synaelle/ytdlp-qt/releases/latest).

### Arch Linux

```bash
sudo pacman -U ytdlp-qt-*-x86_64.pkg.tar.zst
sudo pacman -S --needed yt-dlp deno
```

### Other Linux

Make the AppImage executable and run it. It already holds yt-dlp, ffmpeg and deno.

```bash
chmod +x ytdlp-qt-*-x86_64.AppImage
./ytdlp-qt-*-x86_64.AppImage
```

### Windows

Unzip the folder anywhere and run `ytdlp-qt.exe`. It already holds yt-dlp, ffmpeg and deno.

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
sudo cmake --install build
```

## License

MIT
