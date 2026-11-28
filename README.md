# Ratchet & Clank: Going Mobile — PS Vita port

![Ratchet & Clank: Going Mobile on PS Vita](https://kotaku.com/app/uploads/2025/11/ratchclankmobile.jpg)

A **native PS Vita port** of *Ratchet & Clank: Going Mobile* (Sony Pictures Mobile,
2005, the 176x220 J2ME build). Not an emulator: there is no JVM and no J2ME
runtime — the game's logic is compiled straight from the port's C++ transcription
of the original decompiled bytecode, and every platform call (graphics, sound,
input, files) is implemented natively with vita2d, SceCtrl and SDL2.

It is built on top of [samioan/rac-j2me-remastered](https://github.com/samioan/rac-j2me-remastered),
the Windows remaster of the same game: the port in `goingmobile/port/src_a1/` is
shared, and this fork replaces only the platform layer with a PS Vita one in
`goingmobile/port/src_vita/`.

**Status:** v1.0.1 — playable from the title screen to the end of the story, all
logos, menus, dialogue and gameplay code paths run. Music is the one thing
missing (see [Known limitations](#known-limitations)).

## Changelog

| Version | Changes |
|---|---|
| **v1.0.1** | Circle jumps straight up (it used to hop sideways, because keypad `1` is a *directional* jump in this engine); menu lists repeat by time instead of frames, so a tap moves exactly one entry |
| **v1.0.0** | First PS Vita release |

## What the port adds

| | |
|---|---|
| Native rendering | vita2d / GXM, 960x544, 60 fps presentation, no bilinear mush on the UI |
| Widescreen by default | 16:9 out of the box; Original, Auto, 4:3, 16:10, 16:9 and 21:9 in Settings. Width grows, sprites and the HUD are never stretched |
| Frame rate | Original (30 Hz) up to Unlimited, with interpolated frames between logic steps — the game logic always runs at its intended ~30 Hz |
| Controls | Analog stick + d-pad, PlayStation button layout, menu repeat while held |
| Sound | SDL2_mixer on the Vita's audio out; all effects (WAV) play |
| Saves | MIDI-less, on your memory card in `ux0:data/GoingMobile/saves/`, survives reinstalls of the VPK |
| No extra runtime | No VPK-internal data, no Java, no plugins beyond the usual HENkaku/Enso ones |

## Download and install

1. Get the newest **`RAC-GoingMobile-Vita-*.vpk`** from the
   [Releases page](https://github.com/LokiDSx/Ratchet-ClankGoingMobileVITA/releases).
2. Copy it to the memory card, open it in VitaShell and press **X** to install.
3. **Add the game data** — it is not included (see below), the port cannot start
   without it.
4. Launch **Ratchet and Clank - Going Mobile** from the LiveArea.

Requires a Vita on 3.60–3.74 with HENkaku/Enso (any firmware that installs
homebrew). Uses about 3 MB for the bubble plus the game data below.

### Game data (you supply it)

*Ratchet & Clank* belongs to its rights holders, so no game file is shipped in
this repository or in any release. You need your own copy of the J2ME game —
`RAC-GoingMobile-a1.jar` (version 1.0.20, the 176x220 build).

The port reads the **unpacked** jar. In VitaShell, create the folder
`ux0:data/GoingMobile/data/` and copy the *contents* of the jar into it — all 85
files, flat, `mapData.txt` among them:

```
ux0:data/GoingMobile/
├── data/            contents of RAC-GoingMobile-a1.jar
│   ├── mapData.txt
│   ├── bg_menu.png, arrows.png, bolts.png, ...
│   ├── a.class ... j.class, META-INF/
└── (created on first run) saves/, display.cfg, port.log, audio.log
```

An `.jar` is a zip, so any unarchiver works. On a PC:

```
python tools/extract_jar.py goingmobile-a1      # from this repository
# or simply: unzip RAC-GoingMobile-a1.jar -d ux0_data_GoingMobile/data
```

`META-INF/` and the `.class` files are part of the jar and are needed — copy
everything, not just the images.

## Controls

| PS Vita | In game | In menus |
|---|---|---|
| Left stick / D-pad | Move, aim | Move the cursor, change a setting |
| **Cross** | Fire | Confirm |
| **Circle** | Jump, press again in the air for the second jump | Back / cancel |
| **Square** or **L** | Melee attack | — |
| **Triangle** or **R** | Weapon wheel | — |
| **Start** | Pause | Pause |
| **SELECT + L + R** | Quit to LiveArea | Quit to LiveArea |

The stick is digital with hysteresis, so a slight tilt does not flicker between
directions, and menu lists repeat while a direction is held.

## Settings

Everything lives in the game's own Settings menu, and it is saved to
`ux0:data/GoingMobile/display.cfg`:

- **Resolution** — Original (176x220, black bars), Auto (fill the screen),
  4:3, 16:10, **16:9 (default)**, 21:9.
- **FPS** — Original (30 Hz, no interpolation) or 60 / 90 / 120 / 144 / 165 /
  240 / Unlimited, rendered with interpolated frames.

Widescreen widens the logical canvas and shows more of the level; menus and
dialogue are laid out in the original 176x220 design space and stay centred and
unscaled, with the wallpaper's edge columns continued outwards.

## Building from source

You need [VitaSDK](https://vitasdk.org/) (the `2026-05` build used here has
vita2d, SDL2, SDL2_mixer, freetype, libpng, zlib), CMake and Ninja, plus Python
3 with Pillow only if you want to regenerate the bubble art.

```
export VITASDK=/c/vitasdk        # or wherever it is
export PATH="$VITASDK/bin:$PATH"
cmake -G Ninja -S goingmobile/port -B goingmobile/port/build_vita \
      -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
      -DCMAKE_BUILD_TYPE=Release
cmake --build goingmobile/port/build_vita
```

That produces `goingmobile/port/build_vita/goingmobile_vita.vpk` (the CMake
target also builds the SELF and the VPK). `goingmobile/port/build_vita.sh` runs
the same steps. The Windows targets in the same `CMakeLists.txt` stay untouched
and are skipped in a Vita build (`if(NOT VITA)`).

The port is the upstream C++17 code base, unmodified where possible:

| File | Role |
|---|---|
| `src_vita/main.cpp` | Entry point, data folder discovery, 30 Hz logic with 60 fps presentation, breadcrumb log |
| `src_vita/midp_vita.cpp` | MIDP shim: images via stb_image, `Graphics`/`DirectGraphics`, `RecordStore` on the card, `SoundPlayer` via SDL2_mixer, vita2d presentation |
| `src_vita/input_vita.cpp` | SceCtrl bindings to the port's Action/Context model |
| `src_vita/screen_vita.cpp` | Resolution and FPS settings, side-bar painting |
| `make_vita_sce_sys.py` | Generates the LiveArea art as 8-bit indexed PNGs (the Vita rejects anything else at install with 0x8010113D) |

## Known limitations

- **No music.** The Vita build of SDL2_mixer has no MIDI decoder, so
  `menu.mid` and the level tracks are silent; the game handles it and keeps
  playing. All sound effects work. A soft synth or pre-rendered tracks would
  fix this in a later version.
- **Name entry.** The optional skin-name screen (at least 4 characters) cannot
  be typed on the Vita yet — there is no on-screen keyboard. Circle leaves that
  screen, so it can't soft-lock you; the skin simply stays unnamed.
- **Non-integer scaling.** The canvas is scaled to 960x544 with a point filter,
  so at full screen the pixels are slightly non-square. Original resolution and
  integer-ish aspect modes avoid it.

## Reporting a bug

The port writes to `ux0:data/GoingMobile/`:

- `port.log` — boot breadcrumbs (`--- start`, data folder, window ready,
  `midlet: startApp done`, `--- quit`).
- `audio.log` — SDL2_mixer init, and every file it failed to load.

If the Vita shows a crash screen, `ux0:data/` also gets a `psp2core-*.psp2dmp`
next to it; attaching that plus the two logs is the fastest way to get it fixed.

## Credits and legal

- Original game: Sony Pictures Mobile / Sony Pictures Digital, 2005.
  *Ratchet & Clank* is a trademark of Sony Interactive Entertainment LLC.
- Windows remaster and the shared C++ port:
  [samioan/rac-j2me-remastered](https://github.com/samioan/rac-j2me-remastered) —
  see its README and `NOTICE.md` for the reverse-engineering record,
  attribution and third-party licences.
- PS Vita platform layer, VitaSDK build and packaging: this fork.

This project is not affiliated with, endorsed by, or supported by Sony
Interactive Entertainment, Sony Pictures, Insomniac Games, or the games'
original developers and publishers. **No game data, audio, art or jar is
distributed here** — see [`NOTICE.md`](NOTICE.md).

The repository also contains the upstream Windows ports of *Going Mobile* and
*Clone Home* in `goingmobile/` and `clonehome/`; their documentation is the
[upstream README](https://github.com/samioan/rac-j2me-remastered#readme).
