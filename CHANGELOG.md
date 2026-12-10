# Changelog

## 0.6.0 - 2026-12-10

- **RecompLauncher**: the Windows zip has a `recomplauncher.json`. The launcher asks for
  the Septerra Core folder, starts the game directly (`--game=FOLDER --play`), shows
  Maya's display, game text, sound and controller settings on the game's page, and
  starts it full screen in Big Picture mode. Under the launcher Maya keeps its settings,
  save states, a log (`logs/maya.log`) and the game's own saves in the launcher's data
  folder, so nothing is written into the game folder; Maya's update check is off there
  (the launcher installs updates), on Android too.
- `--play` starts the game at once, past Maya's home page.
- Fixed: on Windows, starting Maya full screen (or switching to it) with the FSR / xBR /
  CRT renderer could leave a black screen with Maya stopped (seen on a Radeon RX 580).
  Full screen there is now a borderless window over the whole display.

## 0.5.1 - 2026-12-10

- Fixed: a save state did not load after restarting Maya ("the state does not match
  this session (sound)"), so a new game had to be started every time. The game's sound
  objects may lie elsewhere in another run; loading now moves them to where the state
  has them. States saved with 0.4 and 0.5 load too.
- Android: on the game's own save screen (*OPTIONS*, *Save Game*), tapping the name box
  opens the phone's keyboard to type the save's name. Letters with accents go in without
  them, as the game's font has none; the keyboard closes with the save screen.

## 0.5.0 - 2026-12-10

- **The game in Brazilian Portuguese**: dialogue, menus, items, skills, places and
  battles, about 6,400 strings. *Settings > Game text*: *Same as menu* (the default),
  English or Português; it takes effect at the next start of the game. The game's font
  gets the letters ã, õ, Ã and Õ it lacked. Equipment names are kept short so they fit
  the game's lists. A save state keeps the text the game had loaded when it was saved.

## 0.4.0 - 2026-12-10

- **Save states**: the whole game at one moment, saved or loaded in under a second,
  anywhere (in battle, in a dialogue, on the map), also after restarting Maya. A quick
  slot and five more, with a picture and the date, on the new *Save states* page; on
  the PC F6 saves the quick slot and F9 loads it. States are compressed with zstd
  (about 30 MB each) and kept in `states/` next to `maya.ini`. They belong to this
  version of Maya: keep saving in the game too.
- **RUN** touch button: on, the party runs everywhere (Shift held, as on the PC);
  tap again to walk. The controller's RT held runs too.
- Cheats: **infinite hit points**, **money** (see it, set it, +1000 / +10000 / max,
  or make it **infinite**: it never goes down), **consumables never run out**, and
  **add items** from a list of the game's own items with what each one does:
  consumables, accessories, armour, footwear, engines, gun modules, blades, knives
  and wrenches, up to 99 each. The story's items (keys, quest objects) and the Fate
  Cards are not in the list, so the story cannot break.

## 0.3.0 - 2026-12-10

- Fixed: on Android, taps and the on-screen buttons other than ESC and OPTIONS often
  did nothing (walking, talking, opening doors, the party's keys). A press and its
  release that arrive together now reach the game as a short press it can see.
- New touch buttons: **PARTY** (Space: the party's subscreens, where SKILL, CARD,
  ITEM and EQUIP work) and **MAP** (Tab); RUN is now **FLEE** (Z flees from battle).
  The controller's Y is Space and R3 is Enter. The Controls page explains which keys
  work where.
- Picture: new filters **FSR** (AMD FidelityFX Super Resolution 1: upscales to the
  screen's resolution, HD, Full HD and more, then sharpens), **xBR** (smooth edges)
  and **CRT** (scanlines), on SDL's GPU renderer with Vulkan (most phones and PCs);
  where Vulkan is missing they fall back to Sharp, which is now a real whole-multiple
  prescale. FSR sharpness and CRT strength in Settings.
- Movies are scaled smoothly (bilinear) instead of in blocks.
- The menu is in **Brazilian Portuguese** or English (Settings → Language; by default
  the system's language). The game's own text stays in English.
- New look: the art of Maya in the launcher and as the app icon.

## 0.2.0 - 2026-12-10

- The game's movies play: the logos and the opening at start, and the story movies
  (QuickTime: Cinepak video and IMA4 sound, decoded by Maya). A key, a click or a tap
  skips one; Settings → Game can turn them, or just the opening ones, off. They stop
  with the game while Maya's menu is open.
- Fixed: the background was drawn as diagonal streaks while the view scrolls into a
  new place (for example going into Maya's house at the start). DirectDraw copies of
  a surface onto itself now go in the right direction.
- Fixed: with the movies on, the game crashed at start (the movie file's path was given
  to the 32-bit game as a 64-bit address).

## 0.1.0 - 2026-12-09

First public version (beta).

- Runs Septerra Core 1.04 (the GOG.com version) from your own installation on
  Windows (x64) and Android (arm64): the original program on Maya's x86 interpreter,
  with SR-Septerra's reimplementation of the Windows functions it calls.
- Launcher and in-game menu (F10, the controller's View button, Back or the MENU
  button on Android): Home, Cheats, Controls, Settings and About, with updates
  from GitHub on Android.
- Touch controls on Android: tap to click, hold for a right click, drag to walk, or
  a trackpad mode; buttons for the game's keys (party members, skill, card, item,
  equip, run, options, Esc, Enter).
- Controllers: the sticks move the pointer, A / B click, the shoulders pick the
  party members, the D-pad opens skills, cards, items and equipment.
- Cheats: full core charge in battle, enemy status, enemy line of sight, hide text,
  the game's frame counter.
- Picture: pixel, smooth or sharp filter, 4:3 or stretched, full screen, window size.
- Music (MP3) and sound effects.

Not yet: the QuickTime movies (the game skips them).
