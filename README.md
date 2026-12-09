# GEOMEUSIC for the FM-1: Paint Blobs

Poster paint on a black sheet. At power-on you get three paint pots, red, yellow and blue, and nothing else. The screen is word-free until you turn a knob: then one short word flashes at the bottom in big pixel letters (122, ECHO, CAROUSEL, JAPAN) and is gone a moment later. Blobs doing things on their own never say a word. A button that picks a mode says its word too (SCL says the scale name); PLAY, REC, SEQ, HOME and OCT stay silent. On a knob with a range the word steps through an in-between amount, always at the same fixed size. Nothing stays on the screen.

Press a key and a big wobbly blob pops out in a random palette colour and sings its note, anywhere on the sheet, at a random place, angle and speed, so the same key never pops from exactly the same spot twice (in the NONE world it sits still at the centre instead). The nine keys on the left are red, the nine in the middle yellow, the nine on the right blue. Every blob also picks a shape at random when it pops out — blob, triangle, square, pentagon, hexagon, diamond, circle or a pale cross — and keeps that shape for its whole life. Every polygon wears a 1-pixel black outline, and every pixel word a 2-pixel one. Left to right on the keys is left to right on the screen and low to high in pitch: all 27 keys are different notes, lowest on the left, no repeats anywhere. At power-on they are C pentatonic. The SCL button steps the scale: pentatonic, a Japanese scale (Hirajoshi, which the word calls JAPAN), minor, major, blues, whole tone, Dorian, Lydian, mixolydian (MIXO), Phrygian (PHRYG), melodic minor (MELODIC), minor pentatonic (MINPENT), Hungarian (HUNGAR), Persian (PERSIA), In-sen (INSEN), augmented (AUG) and chromatic (CHROME). KNOB 4 sets the key (the root note), so any of those scales can be in C, A, D or any other key (the word says C MAJ, A MIN and so on, with MAJ or MIN from the scale you picked).

Let go and the blob keeps going. It bounces off the walls and sings again, softer every bounce until it stops, as it fades darker. While you hold a key its blob stays silent when it bounces, so a bounce never interrupts the note you are holding. A hand playing a key is the lead and plays loud; the auto rain, wall bounces and mixtures all play quieter than a hand, so you can tell them apart, and the echo repeats tail off quickly instead of loop at one level. Where blobs cross, the paint mixes the way real pots do: red on yellow is orange, yellow on blue is green, blue on red is purple, and all three at once is mud. If two different blobs bump properly they merge into the mixed paint, with a splatter, and sing their lower note together. Same-colour blobs feed the bigger one and bounce off. Mud eats whatever it touches for a few seconds, then bursts apart and is gone. A white Lissajous curve of the sound itself runs over the top of the paint, brighter when the sound is loud, and goes away when the field is quiet. Nothing spawns on its own at startup: the sheet stays black and silent until a hand plays. The SEQ button adds a kick drum on every downbeat if you want a pulse to play against. The keys glow dim in the dark. A key under a hand, and a key the REC loop is playing, light up full; the rain, a wall bounce and a mixture light the key of their note more dimly, for as long as it sounds.

For grown-ups, every knob does one thing you can see or hear:

| Control | What happens |
| --- | --- |
| SELECT | Tempo in BPM (40 to 240), shown as a number at the bottom. Blobs move faster or slower with it, and the REC loop is two bars at that tempo. Eight tiny colour squares along the very bottom tick through the bar's quavers in blob colours, always looping: tap REC when the first square lights to start on the bar. |
| ALGORITHM | The world: carousel (shapes ride an evenly spaced ring turning slowly around the centre), bounce (wall hits play only the root or the fifth), or none (one still large shape at the centre, shapes never meet). None is where the toy boots. |
| PRESETS | The one sound for every key: ROUND (sine bass), PLUCK (triangle, at boot), TINE (FM tine EP), DREAM (soft pad), SINE (gentle sine key), PWM (soft PWM strings), STRINGS (analog strings). The whole keyboard changes together. |
| KNOB 1 | The active FX effect's dry/wet intensity, shown as a little 1-pixel bar along the bottom (end pixels always lit, filled between); shapes always spawn at the smallest size. With the effects off, twisting it switches the first effect (LOW) on. |
| KNOB 2 | Echo: how much delay and reverb wet signal (QUIET to ECHO!). The reverb is a hall (long tail). Blobs live about 18 seconds. |
| KNOB 3 | The cellular rule number (0 to 255, starting at the FX mode's preset rule); turn it and the pattern drifts rule by rule onwards from its last row. The SCL button steps the scale. With the effects off, twisting it wakes the sheet on its own (no effect sounds); cycling FX back to NONE turns the sheet off again. |
| KNOB 4 | The key (root note), centred on C: turn left to go down (B, A, G and on) or right to go up, shown as C MAJ, A MIN and so on. |
| MASTER | Volume, full hardware range (no limiter cap). |

Buttons are poking toys:

| Button | What happens |
| --- | --- |
| PLAY | Stop or start the loop (from the top of the bar; the recording is kept, and the REC light blinks slowly while it is held stopped, PLAY's green light on while it plays and its red while held). With no loop recorded it starts or stops the gentle rain instead: the toy plays by itself, rests while you play, and comes back after 8 seconds quiet. It never sounds a note itself. |
| REC | Record two bars of keys at the SELECT tempo, tap again to loop it forever. Note lengths are kept as held (a note still held at the end of the two bars is cut there). Light blinks while recording, stays on while looping. Tap REC while it loops to record a new two bars. |
| SEQ | Kick pattern, tempo-locked to SELECT, cycling off, every beat, bossa (1001001000101000 spread over two bars). Its light flashes on every kick while it runs. |
| ARP | Arpeggio mode, cycling UP, DN, UPDN, RND, OFF: it works a chord frozen with SAVE and the REC loop's own notes (on their own tracks), one note per quaver at the SELECT tempo, each with its own blob. Keys you press while it runs are not in its set: they sound straight away as a melody over the top and never steer the pattern. It rests on any step already ringing from your hands or the frozen chord. Wall bounces still sound on their own. |
| FX | Cycles seven cellular sheets under the paint, each with its own fixed effect (rule 110 + resonant low-pass, 30 + phaser, 101 + tape flutter, 126 + distortion, 90 + vowel formant filter, 45 + bit-crush, 150 + stutter: the sound swells back up and fades away once per step in time with SELECT (a descending sawtooth each step), so KNOB 1 picks the step length — low is a quarter note, then eighth, semiquaver, and up top a 32nd; at zero it is off. Echo repeats ring out past the gate, so turn KNOB 2 up for repeats trailing behind the chops); tap round again to cycle, eighth tap is NONE: plain black sheet, no effect, and the pattern stops. The sheet scrolls six rows per beat at the SELECT tempo, on the same grid as the squares along the bottom. KNOB 1 at zero also turns any effect effectively off. |
| SCL | Next scale (says the scale word). |
| ENV | Cycles the note envelope: SHORT (staccato), MID, OPEN (long notes), then OFF for the sound's own envelope. The attack stays the family's. |
| LFO | Tempo-locked LFO on/off: sweeps the active effect's dry/wet mix up and down twice a bar (each effect has its own low/high ends). |
| EDIT | Throws a fresh random sequence into the REC loop (9 to 13 notes over the two bars, on the quaver grid) and plays it from the top; press again while it plays for a new one. |
| GLO | Swaps the colour scheme: EARTH (the muted browns and greens the toy was born with), NEON (loud C64 brights), DUST (pale dusty rose and sage) and BW (nothing but black and white). Tap to cycle; the sheet, paint and curve all recolour at once, and the pattern underneath does not change. |
| SAVE | Holds the chord under your fingers on its own layer (it says HOLD, and SAVE stays lit): let go and those notes keep ringing there, untouched by hands, loop or arpeggio steps, while the picture plays on; press again to release them (GO). |
| HOME | Stops every sounding note, clears all blobs and clears the REC loop. Nothing else. |
| OCT- | Whole tune down two semitones. |
| OCT+ | Whole tune up two semitones. |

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
