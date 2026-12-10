# Changelog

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
