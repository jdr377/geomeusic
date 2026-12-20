# GeoMusic for the FM-1

Hold three keys. Turn PRESETS under your fingers. Tap GLO once for Cube, then turn ALGORITHM one click right. Watch the shapes cross through the middle as the whole path turns. Tap FX and a sheet of colored cells starts growing underneath.

Try headphones. The nine low keys lean left, the middle nine stay in the center and the high nine lean right. The curve listens to both sides. It keeps turning even when a note sits in the middle.

At startup the toy waits for your hand. A single sign flashes for a moment when you change a setting. There are no menus in play.

## Knobs

| Control | What happens |
| --- | --- |
| SELECT | Tempo from 40 to 240 BPM in steps of two. Starts at 120. The little squares tick eight times per bar. |
| ALGORITHM | From the still center, turn right for Weave, Carousel, Bounce, then back to still. In Weave the path rotates a quarter turn every two bars. Each new shape shrinks on its second lap and disappears after four bars. A held note keeps sounding according to its envelope. In Bounce a released shape can sing at a wall or mix with a neighbor. |
| PRESETS | One sound for the whole keyboard. Pluck, Tine, Dream, Sine, PWM, Strings, Marimba, Reed, Organ, Bell, Square Bass, Harp, Round, Acid, Brass, Wind, then Pluck again. Held keys and the SAVE chord change with it. |
| KNOB 1 | On the filter, center is dry: turn left for resonant low-pass, right for resonant high-pass. On Stutter it picks six bar-locked speeds (1 to 32 per bar, 0 dry); on Ring Mod it sweeps carrier pitch from 40 to 1,523 Hz (0 dry). On the other eight effects it sets dry to wet. Turning it with FX off brings up the filter. The little line shows the position. |
| KNOB 2 | Starts dry in the middle. Turn left for stereo ping-pong echoes, right for a long stereo hall; the sign trails to the bottom left or bottom right as it grows. Each side has 16 clicks. Echo follows SELECT. Its repeats are eighth notes from 81 BPM up, sixteenths from 41 to 80 and thirty-seconds at 40. |
| KNOB 3 | Turn through 256 cellular rules. Each new rule injects a sparse random row at the bottom. The sheet keeps scrolling at six rows per beat, even in silence. |
| KNOB 4 | Walk the root around the circle of fifths, folded between five semitones down and six up from C. Keys under your hand and the SAVE chord follow. |
| MASTER | Volume, including the kick and snare. |

## Buttons

| Button | What happens |
| --- | --- |
| GLO | Neon, Earth, Cube, Pop, Lagoon, Sherbet, Dust, black and white. Each tap shows a strip of color, even on an empty screen. |
| FX | Resonant filter, phaser, tape flutter, drive, talking filter, crush, stutter, ring modulator, wavefolder, stereo jet flanger, lo-fi radio/vinyl, off. Each press starts its own cellular pattern. |
| LFO | Steps through six bar-locked speeds (1, 2, 4, 8, 16 and 32 cycles per bar) before turning off, sweeping the active effect up to KNOB 1. If FX is off it starts with the phaser. |
| ENV | Short, middle, open, then the sound's own envelope. The choice carries across presets. |
| SCL | Seventeen scales, starting with major pentatonic, centered near the same middle register. The 27 keys walk up the scale from left to right. |
| SAVE | Keep the chord at its original volume. Tap again for high, medium, low, then off. With no fingers down it takes the last key, or key 11 if you haven't played yet. |
| ARP | Tap for up, down, up and down, random, off; long-press to switch between eighth and sixteenth notes. Each step pans across stereo with its key. Works through a loop and saved chord, leaving your hands free. With neither, hold a chord and it plays above your fingers. |
| EDIT | Make a fresh two-bar tune and play it immediately. Each press replaces the loop. |
| REC | Record two bars at the current tempo. Tap again to loop early. A new recording replaces the old one. |
| PLAY | Pause or restart the loop. With no loop, start or stop a gentle rain of notes. It gives your hands eight seconds of quiet after you play. |
| SEQ | Tap to place the first kick. Step through straight beats, bossa, skip and heartbeat (with snare on beats two and four, or beat three) without moving the downbeat. After off, the next tap sets a fresh downbeat. |
| OCT− / OCT+ | Move newly played keys by two semitones per press, up to two octaves either way, without shifting notes already looping or held. |
| HOME | Release the notes, clear the shapes and recording, stop rain, arp and drums. The sound, colors, world and effects stay put. |

Build it with the JieLi toolchain and the AC79 SDK, from WSL:

```sh
cd /mnt/e/fm1-geomeusic/geomeusic
JIELI_TOOLCHAIN=$HOME/.jieli/toolchain AC79_SDK=$HOME/fw-AC79_AIoT_SDK python3 tools/build.py
```

The package is `build/geomeusic.fwsc`. To try it without hardware, use the emulator from the folder next door:

```sh
cd ../fm1-emu
cargo run --release -p fm1-live -- --fwsc ../geomeusic/build/geomeusic.fwsc
```

[How it works](docs/DESIGN.md) has the sound layout, the drawing loop and the numbers from the emulator run.

Paint Blobs is the whole toy now: the eleven engines it never played, the Felucca screen and Rainbow mode
came out of the tree in 5.35, and the browser build boots into Paint Blobs too. Sounds saved by older
firmware still load (a dropped engine's sound plays as ANALOG). `tools/bend/` holds a Bend model of the
paint mixing, with its saturation law proved; it runs on the host only.

---

This is a fork of Rainbow mode, which is a fork of [Felucca](https://github.com/hugelton/Felucca) by Leo
Kuroshita (@kurogedelic), Hügelton Instruments. The original work stays GPL-3.0-only (see [LICENSE](LICENSE)
and [LICENSING.md](LICENSING.md)); the bundled fonts and the ported FM6 DSP keep their own licenses in
[LICENSES/](LICENSES/). Installing firmware is at your own risk. This is an independent fan project,
not made or endorsed by M-VAVE.

If an update is interrupted and the FM-1 stays black, check whether a computer sees it as a USB device named
WL80UBOOT (or a USB mass-storage device with ID 4C4A:8057). That is the chip's built-in boot mode, and the
FM-1 can be brought back: try another USB data cable, close every other app that uses MIDI, then run the
web installer again. If it stays in boot mode, [FM-1 Transporter](https://github.com/kurogedelic/FM-1-transporter)
reads and writes the FM-1's flash from a Mac through a Seeed XIAO RP2040 (three wires to the FM-1's USB
lines). Back up the flash first, then write the official firmware (M-VAVE's FM-1.fwsc).
