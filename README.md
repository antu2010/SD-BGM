# SD Background Music

An [Aroma](https://aroma.foryour.cafe/) plugin for the Wii U that plays the **music on your SD card** while you play
other games. MP3, FLAC, WAV and OGG Vorbis; no server, account or network.

Audio goes through [WiiU-AudioBridge](https://github.com/antu2010/WiiU-AudioBridge).

## Features

- Browse albums and songs from the Aroma plugin menu; favorites and most-played songs
- Queue and play-next, shuffle, repeat, seek, sleep timer
- Button shortcuts, optional song pop-ups, TV / GamePad output
- Light on memory, so it can run next to other plugins

## Install

1. Download `SD-BGM-vX.Y.Z.zip` from [Releases](../../releases/latest).
2. Unzip it onto the root of your SD card and merge the folders. It contains the plugin and the AudioBridge module.
3. Put your music on the SD card and turn the plugin on. Every option, folder and shortcut is explained in
   [HELP.md](sd-bgm/HELP.md). The plugin menu opens with **L + D-Pad Down + Minus**.


## AI Use
AI was heavily used to write this plugin's code, the main idea, design and UI/UX were made by me

## Build

You need devkitPro (devkitPPC, wut), WUMS, WUPS 0.8 or newer and libnotifications.

```sh
git clone --recursive https://github.com/antu2010/SD-BGM.git
cd SD-BGM
export DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC
make check-env
make package      # result: dist/sd/
```

`make test` runs the PC-side tests (needs `g++`; some are skipped without `ffmpeg`).

## Release (maintainer)

```sh
tools/release.sh patch --dry-run   # build and package, publish nothing
tools/release.sh patch             # or minor, major, or an exact version such as 1.2.0
```

Needs `zip` and a signed-in [GitHub CLI](https://cli.github.com/) (`gh auth login`).

## Licence

[MIT](LICENSE). Bundled libraries: [THIRD_PARTY.md](THIRD_PARTY.md).
