# Maya

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Play **Septerra Core: Legacy of the Creator** (Windows version 1.04, the GOG.com
release) on **Android** and on Windows, from your own copy of the game.

Maya does not contain any game code, graphics, music or other data. You need your own
installation of Septerra Core. At start-up Maya loads the original `septerra.exe` from
that folder and runs it, unchanged, on its own x86 interpreter. The Windows functions
the game calls (graphics, sound, files, input) are answered by
[SR-Septerra](https://github.com/M-HT/SR)'s reimplementation, on SDL 3.

Maya also carries a fan translation of the game's text (dialogue, menus, items) into
Brazilian Portuguese, in [`lang/maya-ptbr.txt`](lang/maya-ptbr.txt). It replaces the
English strings of your copy while the game runs; your files are not changed.

> Not affiliated with, endorsed by or connected to Valkyrie Studios, TopWare
> Interactive or GOG.com. "Septerra Core" is a trademark of its respective owners and
> is used here only to identify the software this project is compatible with.

## Status

**0.6.0, beta.** The game starts, plays its movies, its title screen, the new game and
the first scenes with music and sound on Windows; the Android version uses the same program.
Development is tracked in [CHANGELOG.md](CHANGELOG.md).

| Component | State |
|---|---|
| x86 interpreter (i386 + x87 FPU), hooks into the game's imports | done, unit-tested |
| Windows API layer (SR-Septerra): DirectDraw, DirectSound, files, registry, timers | done |
| Music (Miles Sound System MP3 streams), sound effects | done (minimp3) |
| QuickTime movies (Cinepak video, IMA4 sound) | done (Maya's own decoder) |
| Launcher / in-game menu, cheats, settings, About and updates | done |
| Android (arm64): touch controls, Bluetooth/USB controllers | done (beta) |
| Game text in Brazilian Portuguese (with ã, õ added to the game's font) | done, beta: tell us about typos or text that does not fit |

Please report anything that looks or sounds wrong, with the place in the game.

## Getting the game files

Install Septerra Core from GOG.com on a PC. The folder Maya needs is the
installation folder: the one with `septerra.exe` and the `.db` files
(`C:\GOG Games\Septerra Core` by default).

- **Windows**: just point Maya at that folder.
- **Android**: copy the whole folder to the phone (USB cable, an SD card, a cloud
  drive), for example to `Download/Septerra Core`, then pick it in Maya.

## Usage

### Windows

1. Download `Maya-x.y.z-windows-x64.zip` from [Releases](../../releases) and extract it.
2. Run `Maya.exe`. On **Home**, click *Choose folder...* and pick the game's folder
   (it is remembered), then press **Play**.
3. During play, **F10** (keyboard) or **View** (Xbox controller) opens the menu and
   pauses the game. Press it again, or choose Resume, to go back.

### Android

1. Download `Maya-x.y.z-android-arm64.apk` from [Releases](../../releases) and install
   it (allow installing apps from your browser or file manager when Android asks).
2. Open Maya, tap *Choose folder...*, allow access to files when asked (Maya reads the
   game folder from your storage; it sends nothing anywhere), open the game folder and
   tap *Use this folder*. Then **Play**.
3. **Back** or the **MENU** button opens the menu and pauses the game.

Maya looks for new versions on this project's GitHub releases when it starts, and
offers to download and install them (Home and About). Nothing else goes online.
Opened from RecompLauncher it doesn't: the launcher installs the updates.

### RecompLauncher

The Windows release carries a [`recomplauncher.json`](recomplauncher.json), so
[RecompLauncher](https://recomplauncher.com) sets Maya up by itself: pick your Septerra
Core folder once, and Play starts the game directly, past Maya's home page. Maya's
display, language and controller settings are on the game's page in the launcher, and
its Big Picture mode starts Maya full screen.

Started by the launcher, Maya keeps everything it writes in the launcher's data folder
for it (`recompdata`): its settings (`maya.ini`), save states (`states/`), its log
(`logs/maya.log`) and the saves made on the game's own Save Game screen (`saves/`),
which otherwise go in `savedata` of the game folder. The launcher backs up the saves and
the settings; save states, about 30 MB each, stay out of the backups. Saves from your game
folder's `savedata` can be copied into `saves/` by hand.

### Touch controls (Android)

The picture stays 4:3 in the middle; the game's keys are buttons on both sides.

| Touch | Direct mode (default) | Trackpad mode |
|---|---|---|
| Tap | Left click where you tap | Left click where the pointer is |
| Hold | Right click (look at, cancel) | |
| Drag | Walk / hold the left button | Move the pointer |
| Two fingers | Right click | Right click |
| R-CLICK button | The next tap is a right click | The next tap is a right click |

Buttons: **1 / 2 / 3** (party members), **PARTY** (Space: the party's subscreens),
**SKILL**, **CARD**, **ITEM**, **EQUIP** (inside the subscreens and in battle),
**FLEE** (Z: flee from battle), **OPTIONS** (X: save, load), **MAP** (Tab), **RUN**
(on / off: the party runs everywhere, Shift held), **ESC**,
**ENTER**, **MENU**. With the menu in Portuguese the buttons are in Portuguese too. Size, opacity, the mode,
the hold time and vibration are in *Controls*.

The game's own save screen (**OPTIONS**, *Save Game*) asks for a name: tap its name box
and the phone's keyboard opens. Letters with accents go in without them (the game's font
has none); the keyboard closes with the save screen.

### Controller

| Button | Does |
|---|---|
| Left / right stick | Move the pointer (LT held: precise, RT held: fast) |
| RT held | The party runs |
| A / B | Left / right click |
| X / Y | Esc / Space (the party's subscreens) |
| LB / RB / L3 | Party members 1 / 2 / 3 |
| D-pad | Skill / Card / Item / Equip |
| R3 | Enter |
| Start | The game's options |
| View (Back) | Maya's menu |

### Keyboard and mouse

As in the original game: the mouse plays it, **Space** opens the party's subscreens,
where **W / E / R / T** pick skills, cards, items and equipment (they also work in
battle), **Q / A / Y** pick party members, **Tab** switches explore and map, **Z** flees
from battle, **X** opens the game's options (save, load), **Esc** skips, **Shift** held
runs. **F6** / **F9** save / load the quick state, **F10** opens Maya's menu, **F11** or
**Alt+Enter** switch to full screen.

### Menu pages

| Page | What it does |
|---|---|
| Home | Game folder, last session, Play / Resume / Exit, picture filter |
| Save states | A quick slot and five more: save or load the whole game at any moment, with a picture of it |
| Cheats | Infinite hit points, full core charge in battle, enemy status, enemy line of sight, money (set or infinite), consumables that never run out, add items (not the story's items nor the Fate Cards), hide text, the game's frame counter |
| Controls | Touch controls (Android), controller and keyboard reference, stick dead zone, pointer speed |
| Settings | Menu language (Português / English), game text (English / Português), filter (pixel / smooth / sharp / FSR / xBR / CRT), 4:3 or stretched, full screen, window size, V-Sync, FPS counter, volume, sound effects, ambient sounds, run by default |
| About | Version, updates, source code, the developer, credits, responsible use |

Settings live in `maya.ini` next to `Maya.exe` (on Android, in the app's folder of the
shared storage, `Android/data/io.github.ald3b4r4n.maya/files`). **The game's saves stay
in the game folder**, as with the original game, so they move between Windows and
Android with it. Save states are in `states/` next to `maya.ini`; Windows and Android
states differ, and a new version of Maya does not load an older one's states.

## Building

Requirements: Visual Studio 2022 or newer (MSVC), CMake 3.24+, Ninja. SDL3, Dear
ImGui and minimp3 are fetched automatically.

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

`build.ps1` does the same from a plain PowerShell prompt.

Android APK: JDK 17 and the Android SDK with platform 35, build tools 35.0.0,
NDK 28.2.13676358 and CMake 3.31.6 (`ANDROID_HOME` / `android/local.properties`).
Build the Windows version first (its downloaded sources are reused), then:

```
cd android
gradlew assembleRelease
```

The APK lands in `android/app/build/outputs/apk/release`. It is signed with the key
named in `%USERPROFILE%\.android\maya-signing.properties` (or the file in the
`MAYA_SIGNING` environment variable: `storeFile`, `storePassword`, `keyAlias`,
`keyPassword`), or with the debug key when there is none. Keys never go in the
repository.

### Development switches

| Variable | Effect |
|---|---|
| `MAYA_PLAY=1` | Start the game at once |
| `MAYA_INPUT=ms:click:x:y,ms:rclick:x:y,ms:key:VK,ms:menu` | Scripted input, in ms from the start of the game; also `kdown:VK:SC` / `kup:VK:SC`, `save:N` / `load:N` (state slots), `money:N`, `item:INDEX:N`, `page:N`, `ch:CODEPOINT` (an accented letter, as from the phone's keyboard) |
| `MAYA_OSK=1` | The phone keyboard for save names also where there is no screen keyboard (logs when it would open and close) |
| `MAYA_STATE_DEBUG=1`, `MAYA_STATE_DUMP=file` | Log save state timings / write a state's raw contents |
| `MAYA_HEAP_SHIFT=n` | Put the game's primary sound buffer n bytes further on (to test loading states made in another session) |
| `MAYA_SHOT=prefix` / `MAYA_UI_SHOT=prefix` | Save the game picture / the window every 2 s (`MAYA_SHOT_MS`: interval, `MAYA_SHOT_FROM`: first one, in ms) |
| `MAYA_EXIT_AT=s` | Quit after s seconds |
| `MAYA_TOUCH_SIM=1`, `MAYA_UI_WINDOW=WxH` | The mouse plays a finger, in a phone-shaped window |
| `MAYA_RENDERER=name` | Use this SDL renderer (e.g. `direct3d11`, `opengles2`) instead of the GPU one on Vulkan |

## Releases

Every version is published on the Releases page. To cut one, bump `VERSION`, add a
`CHANGELOG.md` entry, then tag `vX.Y.Z` and push the tag. CI builds, tests and uploads
the Windows package. The Android APK is attached to the same release with a
`Maya-x.y.z-android-arm64.apk.sha256` file next to it: the in-app updater picks the
newest release with an APK and checks the download against that file.

## How it works

- `src/x86`: the interpreter. It decodes the game's code into blocks, runs them, and
  stops at hooked addresses: the game's imports (`thunks_gen.inc`, made by
  `tools/gen_thunks.py` from SR-Septerra's function list) and a few places of the game
  itself (battle start and end, for the cheats).
- `src/runtime`: SR-Septerra's Windows functions, adapted, plus Maya's DirectDraw,
  window and input layer (`ddraw.cpp`, `user32.cpp`, `host.cpp`) and the music decoder.
  The game runs on its own thread; the guest's addresses are the host's, in the lowest
  4 GB of the address space.
- `src/runtime/savestate.cpp`: save states. The game's two threads stop at safe places
  (the main one asking for its window messages, the sound one waiting for its timer);
  the state is then the game's memory (its program and its heap blocks), both threads'
  registers and the host objects the game holds (open files, the sound pipe, sound
  buffers, music streams), put back at the same addresses when loading.
- `src/frontend`: the window, the menu (Dear ImGui), touch controls, controllers,
  cheats and settings.

## License

MIT for the Maya source code. See [LICENSE](LICENSE). SR-Septerra's files keep their
MIT notice (Roman Pauer).

## Third-party software

Maya uses [SR-Septerra](https://github.com/M-HT/SR) (MIT),
[SDL3](https://github.com/libsdl-org/SDL) (zlib), [Dear ImGui](https://github.com/ocornut/imgui)
(MIT), [minimp3](https://github.com/lieff/minimp3) (CC0), [stb_image](https://github.com/nothings/stb)
(MIT / public domain), [zstd](https://github.com/facebook/zstd) (BSD), AMD FidelityFX Super Resolution 1 (MIT) and xBR by Hyllian (MIT). See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md); the release zip includes their
licence files in `licenses/`.

## Developer

Made by **Antônio Rafael**, Full Stack Developer:
[antoniorafael.com.br](https://antoniorafael.com.br) ·
[AR Software Development](https://arsoftwaredevelopment.com.br).
