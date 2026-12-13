# Playback Controls

Choose which controls appear when you press the centre button in Now Playing on a seventh-generation iPod classic running [RepriseOS](https://github.com/RepriseOS/repriseos). Repeat uses the same strip as Shuffle at the bottom of the screen, keeping the album art and track details visible.

**v0.4.1 is an alpha build** targeting RepriseOS 0.5.3, RVX API 2.6 and the Apple 2.0.5 firmware layout. The Settings icon and revised timing still need testing on an iPod.

## Choose your controls

Open **Settings → Playback Controls**. Look for the play symbol inside two repeat arrows in the preview pane. Each switch defaults to on. Upgrading keeps your existing choices.

| Switch | What turning it off does |
| --- | --- |
| Show Genius | Skips the Genius start control. |
| Show Ratings | Skips the star rating control. |
| Show Shuffle | Skips the Shuffle strip and leaves the current shuffle mode alone. |
| Show Repeat | Skips the Repeat strip and leaves the current repeat mode alone. |

For a short route to Repeat, turn off Genius, Ratings and Shuffle. On a song with Shuffle support, the next press after the scrubber takes you straight to Repeat. Apple still decides whether a track offers Genius, chapter artwork or lyrics. Tracks without Apple's Shuffle layout skip both strips.

## Use Shuffle and Repeat

1. Play a song and tap the centre button until the Shuffle strip appears.
2. Turn the wheel to pick **Off**, **Songs** or **Albums**.
3. Tap the centre button again. Shuffle slides left with your selection still visible as Repeat enters from the right. The slide targets 230 ms and can take longer if screen updates run late.
4. Turn the wheel to choose **Off**, **One** or **All**. Tap the centre button to continue.

MENU still goes back. Holding the centre button opens the usual context menu.

## Install or remove

Get `playback-controls.rvx` from a [release](https://github.com/DrRetroMod/playback-controls/releases) when available, or build it below. Use the RepriseOS Installer extension manager to install the file, eject the iPod, then reload extensions or restart. To remove it, uninstall Playback Controls through the same manager.

If the Settings entry is missing, check **Settings → Extensions** for loading errors. Playback Controls uses four of the eight shared raw hook sites. A conflict or a full hook pool can prevent it from loading.

## Build from source

Use Python 3.11 or newer, GNU Make, a host C compiler and an ARM bare-metal GCC toolchain with binutils. Run these commands from the repository root with the toolchain on your PATH.

```sh
git clone --depth 1 --branch v0.5.3 --sparse https://github.com/RepriseOS/repriseos.git .sdk
git -C .sdk sparse-checkout set rvx-sdk
export SDK="$PWD/.sdk/rvx-sdk"
make CROSS_COMPILE=arm-elf-eabi-
```

The output is `build/playback-controls.rvx`. For Arm GNU Toolchain, use `CROSS_COMPILE=arm-none-eabi-`. Set `PYTHON=python3.11` if needed. No Apple firmware files are required to build.

Run `python3 tests/run.py` for host tests without the SDK. With the SDK configured, `make release` builds the package, runs the tests and writes the RVX and SHA-256 checksum to `dist/`. Supply the same compiler prefix as above. Verify with `(cd dist && shasum -a 256 -c SHA256SUMS)`.

## Device testing

Try hiding each control individually, then hide all four. Check that a single press skips consecutive hidden controls and that scrubbing still works. Test songs with and without Genius support and lyrics.

With both strips enabled, check that Shuffle moves out as Repeat moves in, including after changing Shuffle. Compare the timing with the other Now Playing controls. The Repeat icon should stay vertically centred with a 12-pixel gap from the visible track. Check that another press during the slide or an idle timeout restores Shuffle correctly. Try One at a track boundary and All at the end of a playlist. When reporting a problem, include the firmware version, the four visibility settings and the steps to reproduce it.

## License

[GPL-3.0-only](COPYING). This independent extension includes no Apple firmware.
