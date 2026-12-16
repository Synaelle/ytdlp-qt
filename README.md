<p align="center">
  <img src="icon.png" width="128" alt="ytdlp-qt icon">
</p>

<h1 align="center">ytdlp-qt</h1>

<p align="center">A small Qt app that queues music and video downloads for yt-dlp.</p>

## Install

Download the file for your system from the [latest release](https://github.com/Synaelle/ytdlp-qt/releases/latest). On first start the app downloads whichever of yt-dlp, ffmpeg and deno is not installed yet, and it keeps its own yt-dlp on the latest nightly. The bundled AppImage and Windows zip already carry all three, for computers that should not download anything on first start.

### Arch Linux

```bash
sudo pacman -U ytdlp-qt-*-x86_64.pkg.tar.zst
```

### Other Linux

Make the AppImage executable and run it.

```bash
chmod +x ytdlp-qt-*-x86_64.AppImage
./ytdlp-qt-*-x86_64.AppImage
```

### Windows

Unzip the folder anywhere and run `ytdlp-qt.exe`.

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
sudo cmake --install build
```

## License

MIT
