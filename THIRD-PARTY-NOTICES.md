# Third-party notices

CrossNext derives from CrossPlay and is distributed under MIT (see [LICENSE](LICENSE)). It also ships other people's work,
some of it compiled into the firmware where a licence file cannot travel beside
it. This is that list.

Where a licence is reproduced in full elsewhere in the tree, this file points at
it rather than copying it twice.

## The firmware this forks

**CrossPoint Reader**, MIT, Copyright (c) Dave Allie and the CrossPoint
contributors. Most of the code in this repository is theirs; the reader, the
EPUB engine, sync, the file browser and the network stack in particular. Full
text in [LICENSE](LICENSE), upstream at
[crosspoint-reader/crosspoint-reader](https://github.com/crosspoint-reader/crosspoint-reader).

**FreeInk SDK**, vendored at `freeink-sdk/`. Its own licence travels with it.

## Compiled into the firmware image

**Lucide icons**, ISC, Copyright (c) Lucide Icons and Contributors. Full text at
`freeink-sdk/libs/assets/Icons/lucide/LICENSE`. ISC requires the copyright
notice and permission notice in all copies, and the icons are rasterised into
bitmaps at build time, so this entry is how that notice reaches a flashed
device.

**Noto Sans Symbols 2**, SIL Open Font License 1.1. The Solitaire suit glyphs
are drawn from it. Full text at `src/apps_local/solitaire/art/OFL.txt`, with the
derivation documented in `src/apps_local/solitaire/art/README.md`.

**Be Vietnam Pro**, SIL Open Font License 1.1. The Today sleep screen is set in it.
Full text at `licenses/BeVietnamPro/OFL.txt`. Its clock uses digits from
**Bebas Neue**, same license, at `licenses/BebasNeue/OFL.txt`.

**"celtic" chess pieces**, MIT, Copyright (c) Maurizio Monge, from
[maurimo/chess-art](https://github.com/maurimo/chess-art). Chess's board art is
rasterised from them into `src/apps_local/chess/ChessPieces.h` at authoring
time. Full text at `licenses/pieces/celtic/LICENSE`.

**Peanut-GB**, MIT, Copyright (c) 2018-2023 Mahyar Koshkouei, with parts from
SameBoy, Copyright (c) 2015-2019 Lior Halphon, from
[deltabeard/Peanut-GB](https://github.com/deltabeard/Peanut-GB). The Game Boy app
runs on it. Full text at the top of `src/apps_local/gameboy/peanut_gb.h`. No games
are included.

**michi-c2**, MIT, Copyright (c) Denis Blumstein, from
[db3108/michi-c2](https://github.com/db3108/michi-c2), a C recoding of Petr
Baudis's [michi](https://github.com/pasky/michi). Go's opponent is this engine;
its core is vendored at `src/apps_local/go/michi/` with the eight fork changes
marked in the source. **No repository in the Michi family ships a LICENSE file
and most of its sources carry no header**, so the grant is the sentence in its
README, reproduced in `src/apps_local/go/michi/UPSTREAM-README.md`: "Michi-c2 is
distributed under the MIT licence." This notice is written by hand for that
reason rather than copied from a file.

**MoGo 3x3 playout patterns**, from Gelly, Wang, Munos and Teytaud (2006), as
transcribed by Petr Baudis in [michi](https://github.com/pasky/michi) (MIT,
Copyright (c) 2014 Petr Baudis). Go's opponent compiles them into a 961-byte
truth table, `src/apps_local/go/GoPatterns.h`. The compact nine-position-class encoding is
[ArduGO](https://github.com/jaychan/ardu_go)'s (MIT, Copyright (c) 2026 Jay
Chan), whose independently compiled table this one is checked against byte for
byte. Full text at `licenses/go/LICENSE-ardugo`.

**Libraries linked into the build**, each under its own licence as published:

| Library               | Author          |
| --------------------- | --------------- |
| ArduinoJson 7.4.2     | Benoit Blanchon |
| QRCode 0.0.1          | Richard Moore   |
| PNGdec 1.1.6          | Larry Bank      |
| JPEGDEC               | Larry Bank      |
| WebSockets 2.7.3      | Markus Sattler  |
| Arduino-wolfSSL 5.7.2 | wolfSSL Inc.    |

## Games

Where a game on the shelf carries the name of a published game, that name is
its owner's trademark. CrossPlay implements the games; it is not affiliated
with, endorsed by or sponsored by any of their owners. Game mechanics are not
copyrightable; the names are used to say what the thing is.

## Something missing

If your work is here and this notice is wrong, or your work is here and this
notice does not mention it, open an issue and I will fix it in the next release.


## Reader font pack: Bitter and Lexend Deca

The optional SD font pack (not in this repository) contains unmodified font binaries copied from the supplied CrossInk reference. Bitter is copyright the Bitter Project Authors; Lexend Deca is copyright the Lexend Project Authors. Both are licensed under SIL Open Font License 1.1. Their licenses are in `licenses/reader-fonts/`. These font files are independent of the firmware's application-flash image.


## Study-suite additions

- English Speller Database / SCOWL American English wordlist, release 2026.02.25. The complete upstream notice is in `licenses/wordle/esdb/README_en_US.txt`; provenance records the source URL/hash. Its permissive notices permit reuse with the retained notices. Generated accepted-guess lists are separate from the firmware answer list. Upstream: https://github.com/en-wl/wordlist .
- Chessnut chess art is Apache-2.0, see `licenses/pieces/chessnut/`; Modern/Pixel/Outline render variants derive from that art. Letters uses drawn shapes and existing UI type.

## CrossNext references and branding

The integration base is CrossPlay 1.14.2 / CrossPoint 1.6.5; original copyright
and permission notices remain in LICENSE. CrossInk (uxjulia/CrossInk, MIT) was
used as an interface reference and as the source of the unmodified optional
Bitter/Lexend Deca font files, whose OFL notices remain with them. Its MIT notice
is retained in licenses/CrossInk-MIT.txt. VCodex (franssjz/cpr-vcodex) was inspected
as a reading-statistics and vocabulary workflow reference; this does not imply
that its engine or cache was imported.

The CrossNext logo geometry was supplied by this fork's maintainer. The SVG and
bitmap are generated from the same monochrome pixel grid. Additional light,
warmth, rotation and wallpaper-selection symbols are local MIT interface art;
see licenses/extra-icons/NOTICE.

Binary packages retain full available dependency/font/icon license files under
licenses/ with their source-tree paths. Resource packages retain their own
font, dictionary and illustration notices. Keep those notices with redistribution.

## AnimatedGIF

Static GIF decoding uses AnimatedGIF by Larry Bank / BitBank Software, Inc.,
commit `67cfacafe12ef4926c7713342c57d2a4af040e5e`, under the Apache License 2.0.
Copyright 2020 BitBank Software, Inc. All rights reserved.
Source: https://github.com/bitbank2/AnimatedGIF
The decoder includes local bounds and palette-initialization patches in
`scripts/patch_animatedgif.py`. The license is included in
`licenses/AnimatedGIF-Apache-2.0.txt`.
