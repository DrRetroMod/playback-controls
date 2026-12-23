# Playback Controls

Playback Controls adds a **Repeat** slider after the iPod classic’s built-in **Shuffle** slider in **Now Playing**. This [RepriseOS](https://github.com/RepriseOS/repriseos) extension also lets you choose which controls appear when you press the centre button.

| Shuffle (built in) | Repeat (added by Playback Controls) |
| :---: | :---: |
| ![Now Playing with Shuffle set to Songs](screenshots/shuffle.png) | ![Now Playing with Repeat set to Off](screenshots/repeat.png) |
| Off · Songs · Albums | Off · One · All |

## Use the controls

Press the **centre button** to cycle through the controls at the bottom of the screen. Turn the **Click Wheel** to choose a setting. With both controls enabled, one press slides Shuffle out and Repeat in, keeping the album art and song details visible.

## Choose what appears

Open **Settings → Playback Controls** to show or hide **Genius**, **Ratings**, **Shuffle** and **Repeat** individually. All four start on. Hiding Shuffle or Repeat leaves its current playback mode unchanged.

**For quick access to Repeat**, leave only **Show Repeat** on. One press from the scrubber then takes you straight to Repeat.

Apple decides when Chapter Art and Extra Info appear. If you change Shuffle, pressing the centre button after Repeat returns to playback.

Holding the centre button still opens the usual menu. Scrubbing works as before. Genius appears only on supported tracks. Tracks without a Shuffle strip also skip Repeat.

## Install

**v0.5.2 alpha** needs RepriseOS 0.5.4 or newer. Playback Controls was developed on an iPod classic 7G. It should also work on 6G and 6.5G because [RepriseOS uses Apple firmware 2.0.5 on all three models](https://github.com/RepriseOS/repriseos#compatibility). The 6G and 6.5G have not been tested.

1. Download [`playback-controls.rvx` from the latest release](https://github.com/DrRetroMod/playback-controls/releases/latest/download/playback-controls.rvx).
2. Copy `playback-controls.rvx` to `/Reprise/Extensions/` on the iPod. Eject and restart it.
3. Open **Settings → Extensions → Media** and enable **Playback Controls**.

To uninstall, use **Manage extensions** in RepriseOS Installer.

<details>
<summary>Playback Controls is missing from Settings</summary>

Check **Settings → Extensions** for a loading error. Playback Controls uses four of the eight shared raw hook sites in RepriseOS. If another extension uses the same site or too few sites are free, Playback Controls cannot load.

</details>

<details>
<summary>Build and test from source</summary>

Use Python 3.11 or newer, GNU Make, a host C compiler and an ARM bare-metal GCC toolchain with binutils. Run these commands from the repository root.

```sh
git clone --sparse https://github.com/RepriseOS/repriseos.git .sdk
git -C .sdk sparse-checkout set rvx-sdk
git -C .sdk checkout 52ebc1c6ee92d486da581d764d6498ed0f57aa2d
export SDK="$PWD/.sdk/rvx-sdk"
make release CROSS_COMPILE=arm-none-eabi-
(cd dist && shasum -a 256 -c SHA256SUMS)
```

Use `CROSS_COMPILE=arm-elf-eabi-` for the Rockbox toolchain. Set `PYTHON=python3.11` if needed. The build uses the pinned RepriseOS SDK (RVX API 2.30) and writes `dist/playback-controls.rvx`. No Apple firmware files are needed.

Run `python3 tests/run.py "$SDK"` to test the controls on the host.

</details>

[GPL-3.0-only](COPYING) · Dr.RetroMod
