# Credits

GEOMEUSIC (Paint Blobs) builds on [Felucca](https://github.com/hugelton/Felucca), the synthesizer
firmware for the M-VAVE FM-1 by Leo Kuroshita and Hügelton Instruments (GPL-3.0): its sound
engine, hardware layer, storage formats, editor protocol and installer. It grew out of Rainbow
mode, the fork in between; in 5.35 Rainbow's own screen, friends and games came out, and Paint
Blobs became the whole toy. The paint mixing, blobs and screen are new work in this repo.

Rainbow mode's friends and games came from ideas on r/MVaveFM1: u/veecheech, u/nutty_cartoon,
u/lastapoc, u/theskyisfalling1, u/Yablan, u/litomanu, u/ReallyLongLake,
u/Competitive_Tank_150, u/jrej, u/Quaglek and @eyeball226 (YouTube) all shaped that tree.
The full table was in this file before 5.35, and the git history and RELEASES.md keep it.

The browser emulator follows X0X by charlesvestal (GPL-3.0, https://github.com/charlesvestal/fm1-x0x):
the worklet, the device clock driven by its audio, the exports.

Fonts and synthesis:

- Inter Tight by The Inter Project Authors (SIL OFL 1.1): the firmware's text, rasterised at build time.
- DotGothic16 by The DotGothic16 Project Authors (SIL OFL 1.1): the browser emulator's knob labels.
- Misaki Gothic 2nd by Num Kadoma (free licence, `LICENSES/Misaki.txt`): a site-tooling font in this tree.
- msfa from Dexed by Google Inc. and Pascal Gauthier (Apache-2.0): the FM6 engine's synthesis.

Everything else: original work in this repository, GPL-3.0.
