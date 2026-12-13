# Playback Controls

Change Repeat directly from Now Playing on a seventh-generation iPod classic running [RepriseOS](https://github.com/RepriseOS/repriseos). The extension reuses the Shuffle strip at the bottom of the screen so the album art and track details stay visible.

**v0.3.4 is an alpha build** targeting RepriseOS 0.5.3, RVX API 2.6 and the Apple 2.0.5 firmware layout. The updated animation and icon placement have passed simulated tests and still need testing on an iPod.

## Use it

1. Play a song and tap the centre button until the Shuffle strip appears.
2. Turn the wheel to pick **Off**, **Songs** or **Albums**.
3. Tap the centre button again. The Repeat strip slides in from the right with a target duration of 270 ms. Late UI updates extend the slide to avoid skipping intermediate positions. The Classic Repeat icon is vertically centred and anchored 10 pixels left of the slider frame, like Shuffle. The visible gap can vary because Apple centres the labels within that frame.
4. Turn the wheel to choose **Off**, **One** or **All**. Tap the centre button to continue.

Under **Settings → Playback Controls**, Show Shuffle and Show Repeat are both on by default. Hide Shuffle to go straight to Repeat. Hiding a control leaves its playback setting unchanged. Holding the centre button opens the usual context menu.

Tracks that lack Apple's Shuffle layout skip both strips.

## Install or remove

Get `playback-controls.rvx` from a [release](https://github.com/DrRetroMod/playback-controls/releases) when available, or build it below. Use the RepriseOS Installer extension manager to install the file, eject the iPod, then reload extensions or restart. To remove it, uninstall Playback Controls through the same manager.

If the Settings entry is missing, check **Settings → Extensions** for loading errors. Playback Controls uses two of the shared raw hook sites. A conflict or a full hook pool can prevent it from loading.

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

Compare the slide direction and timing with the other Now Playing controls. Check that changing Repeat preserves Shuffle, that the icon and highlight update as the wheel turns, and that idle timeout restores the correct strip on the next visit. Try One at a track boundary and All at the end of a playlist. When reporting a problem, include the firmware version, both visibility settings and the steps to reproduce it.

## License

[GPL-3.0-only](COPYING). This independent extension includes no Apple firmware.
