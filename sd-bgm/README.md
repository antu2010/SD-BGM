# SD Background Music

An [Aroma](https://aroma.foryour.cafe/) (WUPS) plugin that plays **music files from the SD card** in the background while you play other Wii U games. No server, account, network or FFmpeg is required: MP3, FLAC, WAV and OGG Vorbis are decoded by the bundled libraries.

The standalone repository build, AudioBridge dependency and test instructions are in [`../README.md`](../README.md). Every option, screen and shortcut is documented in [HELP.md](HELP.md).

## What it provides

- Background music through AudioBridge on the TV, GamePad or both, with pause, skip, seek, volume, shuffle and repeat.
- A player screen in the Aroma plugin menu (L + Down + -): now playing, progress, controls, seek and sleep timer.
- Music picker for most-played songs, favourites, albums and tracks; queue, play-next and up-next controls.
- Configurable game-time button shortcuts and optional notifications.

## Build and tests

From the repository root use `make all`, `make package` and `make test`. The lower-level targets are `make -C sd-bgm` and `make -C sd-bgm test` (the test target also works without devkitPro). The plugin requires the AudioBridge module at runtime; its SDK is built from the bundled `audiobridge/` folder.

For file formats, paths, settings and third-party decoder licences, see [HELP.md](HELP.md) and [THIRD_PARTY.md](THIRD_PARTY.md).
