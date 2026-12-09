# GEOMEUSIC licensing

GEOMEUSIC is free software, licensed under the GNU General Public License, version 3 only
(`GPL-3.0-only`, full text in `LICENSE`). It builds on Felucca's sound engine and hardware
layer (below); Paint Blobs itself is new work in this repo under the same licence.

Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments (the Felucca code this
builds on; file headers say where), and the GEOMEUSIC contributors (see file headers).

## What is GPL-3.0-only

Every file in this tree that carries an `SPDX-License-Identifier: GPL-3.0-only` header:

- the firmware: `firmware/` (app, HAL, update loader)
- the build script and tools: `build.sh`, `tools/`
- the web pages (installer, editor, the browser emulator `web/emu/`) and their tests: `web/` (not the Fukiai and DotGothic16 fonts, below)
- the host tests: `tests/`

One source file is a port and keeps the licence of its original:
`firmware/src/fm6_core.c` (msfa, Apache-2.0). The firmware built with it is GPL-3.0-only as
a whole.

You may use, study, change and share GEOMEUSIC under the GPL. If you distribute it, or
firmware derived from it, you must also give your recipients its complete corresponding
source under the same licence. That includes devices that ship with modified GEOMEUSIC inside.

## Felucca

GEOMEUSIC's sound engine, hardware layer, storage formats, editor protocol and
installer grew out of Felucca, the multi-engine synthesizer firmware for the M-VAVE FM-1
by Leo Kuroshita and Hügelton Instruments (GPL-3.0-only, https://github.com/hugelton/Felucca).
Rainbow mode, the fork in between, is where the tree this came from lived; its screen,
friends and games came out in 5.35. The Felucca code that remains keeps its original
copyright headers.

## Third-party material (what still ships)

| What | Licence | Where |
| --- | --- | --- |
| Inter Tight font by The Inter Project Authors: the UI text, rasterised into the firmware at build time (`tools/gen_aa_font.py`; the generated tables are not offered as a font, and the font declares no Reserved Font Name) | SIL OFL 1.1 | `assets/fonts/InterTight[wght].ttf`, `LICENSES/OFL-InterTight.txt` (also `assets/fonts/OFL.txt`) |
| msfa by Google Inc. and Pascal Gauthier, from Dexed (<https://github.com/asb2m10/dexed>): the FM6 engine's synthesis, ported to integer C (Dexed itself is GPL-3.0; only msfa is used; the FM6 factory patches are Felucca's own) | Apache-2.0 | `firmware/src/fm6_core.c`, `LICENSES/Apache-2.0-msfa.txt` |
| X0X by charlesvestal (<https://github.com/charlesvestal/fm1-x0x>), a Felucca fork: the design of the browser emulator (the worklet, the device clock driven by its audio, the exports); its files credit it in their headers | GPL-3.0 | `web/emu/` |
| DotGothic16 font by The DotGothic16 Project Authors (<https://github.com/fontworks-fonts/DotGothic16>): the browser emulator's knob labels, served with its page (cut to printable ASCII; the font declares no Reserved Font Name) | SIL OFL 1.1 | `web/emu/fonts/DotGothic16-subset.woff`, `LICENSES/OFL-DotGothic16.txt` (also `web/emu/fonts/OFL.txt`) |
| Fukiai icon font by Hügelton Instruments (<https://github.com/hugelton/Fukiai>): the web editor's icons | MIT | `web/fukiai.ttf`, `web/FUKIAI-LICENSE.txt` |
| Misaki Gothic 2nd font by Num Kadoma (<https://littlelimit.net/misaki.htm>): a site-tooling font in this tree (`tools/fonts/misaki_kana.bdf`); not in the firmware | Free (unlimited permission to use, copy and distribute, with or without modification) | `LICENSES/Misaki.txt` |
| JieLi AC79 SDK by JieLi Technology: three of its files go into every `.fwsc` package (below); none are in this tree | Apache-2.0 | `LICENSES/Apache-2.0.txt` |

## JieLi SDK files in the packages (Apache-2.0)

A `.fwsc` package made by `tools/build.py` (with `tools/fm1pkg_make.py`; this is the package the
web installer installs) holds three unmodified files from the JieLi AC79 SDK
(<https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK>, `cpu/wl82/tools/`). They are read from your SDK
checkout at build time (see BUILDING.md); no SDK files are in this tree.

| File in the package | What it is |
| --- | --- |
| `uboot.boot` | the first-stage boot loader (SPL) |
| `cfg_tool.bin` | the chip configuration block |
| `eq_cfg_hw.bin` | the default hardware EQ table |

They are licensed under the Apache License, Version 2.0 (`LICENSES/Apache-2.0.txt`), not under
the GPL, and their copyright stays with JieLi Technology. The SDK has no NOTICE file. Apache-2.0
files may be distributed together with GPL-3.0 code; GEOMEUSIC itself stays GPL-3.0-only.

Every distribution of a package carries the licence texts with it: the release folder
(`tools/build.py --release`) and the site (`web/make_site.py`, next to the package in
`firmware/` and linked from the installer page).

## No vendor material

No M-VAVE material is part of GEOMEUSIC. The firmware links no vendor code and contains no vendor
data, and the packages hold only GEOMEUSIC and the three SDK files above. The installer's
"Return to official V15" holds only the official file's size and SHA-256: you select the
official firmware file you downloaded yourself, and it is checked and installed in your browser,
never uploaded or redistributed.

## Contributions

Contributions are welcome under GPL-3.0-only.

## Trademarks

"Felucca" and "Hügelton Instruments" are names of Hügelton Instruments.

"M-VAVE" and "FM-1" are trademarks of their respective owners. GEOMEUSIC is independent
firmware that runs on FM-1 hardware. It is not affiliated with, endorsed by or supported
by those owners.

## Radio

GEOMEUSIC never enables the Bluetooth / Wi-Fi radio of the hardware.

## The installer's m-bootloader step

`web/m-bootloader/fm1-uboot-1.2.fwsc` is m-bootloader 1.2 by Julius Vitkauskas (MIT, `web/m-bootloader/LICENSE`), from
github.com/jvitkauskas/m-bootloader. The site publishes it next to the firmware with its licence
(`firmware/m-bootloader-LICENSE.txt`). The installer's m-bootloader step, its check for M-VAVE's Open firmware and its
port names in `web/fm1ota.js` follow fm1-base's installer by Charles Vestal (MPL-2.0, github.com/charlesvestal/fm1-base),
which credits Chris Farrell's fm-static for the Open firmware's identities. MPL-2.0 lets that code sit in this GPL-3.0
project (MPL-2.0, section 3.3).
