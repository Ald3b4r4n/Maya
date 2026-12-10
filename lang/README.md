# Game text translations

`maya-ptbr.txt`: the text of Septerra Core in Brazilian Portuguese, built into Maya
(tools/embed.cmake) and used when *Settings > Game text* is Português (or *Same as
menu* with the menu in Portuguese).

One string a line, UTF-8: `RECORD ID<TAB>text`, where RECORD is the text.db record
(hex) and ID the string's number in it. `|` separates an item's name from its
description, `{xx}` is a raw character code in hex, `#` starts a comment. See
`src/runtime/game_text.h`.

The game's lists are narrow: an equipment name wider than about 99 pixels of the
game's font (about 12 letters) is cut at a word.
