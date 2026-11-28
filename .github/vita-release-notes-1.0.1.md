Native PS Vita port of *Ratchet & Clank: Going Mobile* (J2ME, 2005) — built from the game's decompiled code, running on vita2d and SDL2. Not an emulator: no JVM, no J2ME loader.

## What's new in v1.0.1

- **Circle jumps straight up.** Jump in this engine is the up direction (`game.cv == -1`); keypad codes 1 and 3 are directional hops that force a sideways leap, which v1.0.0 sent. Circle now matches the d-pad up exactly, double tap included.
- **Menu navigation no longer skips entries.** Repeat was a six-frame counter, i.e. ten times a second at 60 fps with no initial delay. It is timed now: hold 400 ms for the first repeat, then every 150 ms, independent of the frame rate setting.

## What's in this release

- `RAC-GoingMobile-Vita-v1.0.0.vpk` — installable bubble (`RACM00001`), 2.4 MB.
  **No game data inside**, so the VPK can be redistributed freely.

## Install

1. Copy the VPK to the memory card and install it with VitaShell (X).
2. Add your own game data: unpack your `RAC-GoingMobile-a1.jar` (v1.0.20, the 176x220 build) and copy **all 85 files** — `mapData.txt`, the PNGs, the `.class` files and `META-INF/` — into `ux0:data/GoingMobile/data/`. An `.jar` is a zip; `tools/extract_jar.py goingmobile-a1` in the repository does it too.
3. Launch **Ratchet and Clank - Going Mobile** from the LiveArea.

Required layout:

```
ux0:data/GoingMobile/
├── data/        contents of RAC-GoingMobile-a1.jar (mapData.txt at the top here)
├── saves/       created on first run, holds RANDCSm.rms
├── display.cfg  created on first run
└── port.log, audio.log
```

## Controls

| Button | In game | In menus |
|---|---|---|
| Stick / D-pad | Move, aim | Navigate |
| Cross | Fire | Confirm |
| Circle | Jump (press again in the air for the second jump) | Back |
| Square or L | Melee | — |
| Triangle or R | Weapon wheel | — |
| Start | Pause | Pause |
| SELECT + L + R | Quit | Quit |

## Features

- Native vita2d/GXM presentation at 960x544, 60 fps, game logic at its original ~30 Hz with interpolated frames.
- Widescreen **16:9 by default**; Original, Auto, 4:3, 16:10, 16:9 and 21:9 selectable in Settings. More of the level, no stretched sprites or HUD.
- FPS: Original, 60 up to 240, or Unlimited.
- Analog stick with hysteresis, menu repeat while held, PlayStation button layout.
- Saves and settings on the memory card, kept across VPK reinstalls.
- All sound effects work (SDL2_mixer).

## Known limitations

- **No music**: the Vita SDL2_mixer has no MIDI decoder, so the `.mid` tracks are silent. Effects are unaffected.
- **No on-screen keyboard**: the optional skin-name screen can't be typed on; Circle leaves it, nothing locks up.
- Point-filter scaling to 960x544, so full-screen pixels are slightly non-square.

## Bug reports

Attach `ux0:data/GoingMobile/port.log` and `audio.log` (and the `psp2core-*.psp2dmp` if the Vita produced one). Build instructions and the full technical write-up are in the [README](https://github.com/LokiDSx/Ratchet-ClankGoingMobileVITA#readme).

## Credits

Windows remaster and the shared C++ port: [samioan/rac-j2me-remastered](https://github.com/samioan/rac-j2me-remastered). Original game © Sony Pictures Mobile, 2005. *Ratchet & Clank* is a trademark of Sony Interactive Entertainment LLC. No game data is distributed here; you supply your own copy.
