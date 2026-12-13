# How Paint Blobs is built

## Stereo panel, December 13, 2026

The [control guide](../README.md) describes the current toy. The earlier design
notes below record the versions that led here. In particular the old knob ranges,
screen words, channel routing and performance figures belong to those versions.

The FM-1 already writes interleaved left and right samples to ALNK0. The three
nine-key groups now pan to −20, 0 and +20 on the engine's 64-step half range.
The kick, mixes and saved chord sit in the center. KNOB 2 starts at zero.
The quiet chorus belongs to the instrument even at zero.

* Left of zero, two read heads share a 32,768-sample feedback line. The first
  repeat leans left. A quieter second repeat leans right and feeds the low-pass
  feedback path. Tempo changes crossfade the old and new heads over 512 frames.
  Both reads must fit the ring, so the spacing halves below 81 and again below
  41 BPM. The dry detent fades the return and invalidates the old history.
* Right of zero, the four combs feed the two existing diffusers. A second tap
  137 samples ahead in the last diffuser adds width. The two channels get
  opposite signs for that tap, so summing them cancels it. The hall has six
  seconds to ring down after the player stops feeding it.

The display reads 512 stereo pairs at half rate, the same 2 KiB as the old
1,024 mono samples. It averages four consecutive pairs at a time. Each channel
gets six Fourier bins over 128 points, about 43 to 258 Hz. Absolute sample
position supplies the phase reference. X follows the left side and Y follows
the right with a slowly rotating phase offset. This is a musical drawing,
so it should not be used to measure stereo phase. The brightness gate sums
absolute levels on both sides so opposite signals still draw a figure.

During synthesis we measure the largest radius of the 256 points, estimated
as the larger absolute coordinate plus three eighths of the smaller one.
One gain applies to the entire figure. The usual key gain holds to 64 px,
then the displayed radius approaches 106 px. Peaks take effect immediately.
The peak estimate drops by about 1/16 of the difference per scope update
and resets in silence. This preserves the relative sizes of the lobes with
one extra state variable and no extra pass over the points.

Weave follows (sin 2t, sin 3t) over two bars. The old cos 2t made both
coordinates functions of sin t, so shapes retraced an arc. Pitch and slot
spread the shapes along the new path. The whole path turns clockwise by
90° per lap. Both phases integrate tempo so a speed change keeps the
current position. Shapes cross without colliding. Each spends the first
lap at full size and shrinks away over the second, independent of the
hand's gate. Switching worlds retains the fraction of life remaining.

The cellular grid uses two words per 60-cell row. Each rule operates on the
whole word, with the last real column wrapping into column zero. KNOB 3
recomputes the bottom row from its parent without advancing the ring or
the band clock. If the parent is uniform, a temporary seed supplies all
eight neighborhoods so the next rule can grow again. Color bands
are indexed at row birth. A palette swap remaps those indices without changing
the pattern. The curve checks the luminance of the actual RGB565 pixel below it.
All outlines and curves still use integer pixel masks.

### Measuring the crowded scene

The old input script started during the animated splash and left the world
at Still. The revised `tools/perf_scenario.py fullfield` selects Bounce at
2,300 ms, then FX, then all 27 keys in order. With the same Windows fm1-live
executable, `FM1_STRICT=1`, `FM1_NO_LOOPSKIP=1` and `GM_PERF_TRACE=1`,
subtract the four `gm_perf` counters at 5,800 ms from those at 7,800 ms.
The first is paints, the third is LCD bytes and the fourth is 24 MHz ticks
inside paint, including time spent in interrupts.

| Firmware | Paints in 2 s | Paints/s | ms/paint | LCD bytes/paint |
| --- | ---: | ---: | ---: | ---: |
| 49b8707 | 59 | 29.5 | 29.71 | 46,498 |
| Stereo panel | 82 | 41.0 | 20.09 | 33,828 |
| Rotating Weave build with whole-curve gain | 95 | 47.5 | 15.46 | 26,420 |

Run `tools/perf_scenario.py weave` for the same sheet and key timings
with ALGORITHM turned right into Weave. Over the same two seconds, the
stereo panel build drew 94 frames (47 fps, 18.45 ms/paint, 36,559 bytes/paint).
The rotating version drew 96 (48 fps, 17.42 ms/paint, 34,496 bytes/paint).

These figures compare the complete builds with the same inputs. The images
and effects differ. A separate 62-second timed-LCD bench with the default
`stress` seed reported zero starved audio halves on the uninstrumented build.
Neither check measures a physical FM-1.

## Earlier design notes

Paint Blobs is the GEOMEUSIC toy in `firmware/src/geomode.c`. It is not a rewrite of the
tree: the sound engine and the hardware layer are Felucca's, and `geomode.c` takes
over the keys, the drawing loop and the LEDs. Since 5.35 the rest of the tree is gone
too: the other eleven engines, the Felucca screen and Rainbow mode were removed, and
the browser build boots into Paint Blobs as well. No permanent word is on the screen,
including at power-on: `geomode_splash()` in `geomode.c` draws three paint pots on
a black sheet instead of the Felucca splash. The only words are the momentary
pixel ones below.

## Three pots, and the mixtures you make

All 27 keys are unique notes, low to high: `gm_note_key(k)` walks the scale
SCL has scrolled to from key 0 (pentatonic at power-on), repeating the
pattern at the octave, plus KNOB 4's root offset and the OCT transpose. No
pitch repeats on the keyboard (checked for all seventeen scales: pentatonic
spans MIDI 36 to 98, major and dorian 36 to 81, chromatic 36 to 62). The colour and sound
still change at keys 9 and 18; only the pitch restart is gone. `gm_trigger()`
plays the note on the pot's track and spawns a blob anywhere on the sheet
(the blob's display colour is a fresh random palette entry rolled in
`gm_spawn_paint()`, and its mixing paint a random pure primary, so spawned
mud no longer takes the field in BOUNCE):
X and Y are both randomised on every spawn (nothing about the place depends
on the note), so no key ever pops from precisely the same spot twice, and
the direction and speed are random too. In the NONE world the spawn instead
replaces everything with one large still shape at the centre.

SCL scrolls seventeen scales: PENTA (major pentatonic), JAPAN (Hirajoshi, 0 2 3 7
8), MINOR (natural minor), MAJOR, BLUES, TONE (whole tone), DORIAN, LYDIAN,
MIXO (mixolydian), PHRYG (phrygian), MELODIC (melodic minor), MINPENT (minor
pentatonic), HUNGAR (Hungarian minor), PERSIA, INSEN, AUG (augmented) and
CHROME (chromatic; the scale tables are twelve slots wide for it). Right
KNOB 4 sets the key: the root (a centred offset of −5..+6 semitones from C), so any scale
can be in any key; its word adds MAJ or MIN from the scale's own flavour
flag, giving C MAJ, A MIN and so
on. There is one sound on the whole keyboard at a time (`gm_apply_family()`:
PRESETS picks ROUND, PLUCK, TINE or DREAM and applies that one engine,
preset, wave, envelope and sends to every track; the tracks stay separate
parts only so notes can overlap). The colours and shapes still change
along the keys, the sound does not. KNOB 1 is the FX dry/wet, KNOB 2 echo,
KNOB 3 the CA rule and KNOB 4 the key; blob lifetime is fixed at its old default
(about 18 seconds divided by the SELECT speed). ARP runs the arpeggio (below).

| Keys | Paint | Shape |
| --- | --- | --- |
| 0-8 | red | random form per note |
| 9-17 | yellow | random form per note |
| 18-26 | blue | random form per note |

Track 3 is the mixed paints and track 4 is sparkle blips, all in the same
sound: feeds, merges and button tricks play short notes there with no blob of
their own.

A blob lives alone after the key is let go. It bounces, and a wall hit replays its own
note at half its remaining loudness, gated for 150 ms (longer for mixed
paints), at most two wall notes per frame, never two within 140 ms and never
twice within 500 ms from one blob. While a
hand holds that pitch a bounce says nothing at all (it still squashes): the old
behaviour re-attacked the held note at every wall hit and cut across the player. Opacity is per
blob: `life` is set at spawn (about 18 seconds at the middle speed, divided by the
SELECT speed), and mud lives 2.6 seconds. There are no splatter droplets and
no ghost trails any more: merges, mud eating and SEQ make no extra shapes.

Velocity says who is playing. A hand on a key plays at the hardware-default
velocity 100 on every pot (the FM-1 keys have no velocity sensing, so stock
Felucca uses 100), and so does the REC loop replaying a hand. The master path
is hardware-default too: `geomode_master()` no longer caps MASTER or lowers
the limiter ceiling (the old small-ears cap pinned the bench peak at 1224;
without it the same bench peaks at 7653), so velocity differences are
actually audible. Everything the toy does by itself plays quieter than that
100: the auto rain at about half (55), a merged chord at 10% of its parents'
key-trigger velocities (about 10, with its sparkle blip at 12), and the feed
and mud sparkle blips at 36 and 40, pitched from their parents' own
notes. The wall echoes go 25%, 10%, 4%
of the played note (a quarter at the first hit, halved again from the
earlier half at the player's request, each gated for half the usual tap;
retriggers ride track 4, the
background track, whose filter `gm_apply_family()` darkens per family,
so they have a cutoff of their own and hand notes are untouched; every
hit keeps two fifths of the stored velocity,
with 500 ms per blob and 140 ms global gaps) and then stop, while the blob
keeps bouncing visually. The audio delay got the same treatment: its wet mix is down (G_DMIX
38 to 24) and its feedback is down (G_DFDBK 42 to 30), so each repeat is about
a fifth of the one before and gone in a few repeats. The reverb is a hall now:
G_RSIZE 40 to 115 (comb feedback about 0.94) and G_RDAMP 55 to 30, with the
REV send base raised 28 to 34; KNOB 2 (echo) scales the delay and reverb wet
sends together. In a bench recording the auto rain alone measured about a
third of the RMS of a hand playing every 400 ms.

The key lights follow the same sizes (`gm_leds()` in `geomode.c`). A held
key and a REC loop note, both at velocity 100, light their key full. The
rain (55), a wall bounce (about 25, then 10, then 4) and a mixture (about
10) light the key of the pitch they sound at the mid level (`fm1_led_mid`:
lit 1 frame in 8, over the glow), and only while their gate is open; a
blob still bouncing after its note let go is back to the idle dim glow
every key and button keeps. The pitch's key comes from
`gm_key_of_note()`, which searches `gm_note_key()` as the scale, root and
OCT transpose stand now, so a harmonized wall or mixture note lights the
key that plays that pitch today; a pitch no key plays lights nothing.
Before this, keys 0, 9 and 18 (13 for mixtures, 4 for sparkle) stayed
full lit for a blob's whole life, whatever key had played it and long
after it fell silent. On the SMK-37 the same picture goes to the pads,
the mid level at a quarter of full. The lights also needed
`led_pos_init()` (in `geomode_init()`): it fills the table that maps each
key and button id to its matrix column and row, and nothing on the
geomode path called it, so `led_put()` wrote every LED to column 0 bit 0,
a row bit with no LED behind it. No key light showed at all before; the
emulator's LED on-fractions were empty with keys held down. Rainbow mode
sets the table up in `kid_enter()`; the SMK-37's `led_pos_init()` is a
no-op because its `led_put()` is one flag per id.

## Mixing, merging, feeding, mud

Two layers of mixing, both from paint pots, not from colour maths tricks:

- **Overlap.** Each pixel adds up how much red, yellow and blue paint covers it
  (amount 1-4 per blob from its opacity, a mixed blob contributing to each of its
  primaries). The totals name a paint: red+yellow is orange, yellow+blue is green,
  blue+red is purple, all three is mud. Fresh paint is full poster colour; a fading
  blob washes toward the black sheet, so old paint dims without changing hue.
- **Merging.** If two different blobs' centres come within half the sum of their
  radii, they fuse into the mixed paint (pentagon orange, hexagon green, diamond
  purple, blob mud), play the lower note on track 3 and ring for a second. A merged blob cannot merge again for 350 ms, so a third
  primary can still catch it afterwards and make mud.

Same-paint blobs that touch at three quarters of the sum of their radii feed: the
bigger grows 10% (cap 1.5x), the smaller squashes, they swap velocities and part, and
track 4 blips a pentatonic sparkle. Mud eats any blob it bumps (mud grows 5% to
a 1.15x cap) and is gone in 2.6 seconds. It is the one
greedy thing in the toy, on purpose, and it does not last.

Shapes are polygons with a jelly spring: a scale and velocity per blob, springing
toward true size, kicked by spawns (from 150/256, a gentle swell with one
small overshoot), wall hits, merges and feeds. Each note draws one of
eight forms at random when it spawns — blob, triangle, square, pentagon,
hexagon, diamond, circle, cross — and keeps it for its whole life (the
colour is always the true paint, crosses excepted: they are pale stone).
Only the blob form wobbles (a gentle two-lobed radius
modulation, about ±9%); the poster polygons hold canonical poses —
triangle and pentagon point up, square flat, hexagon flat-top, diamond
point-out — and do not spin, so they read as their shapes at the half
resolution (a slowly rotating triangle just looks like a wobbly blob).
The jelly amount is fixed (there is no knob for it any
more: users could not perceive what it changed, and the LFO button's boost is
gone too). KNOB 2 is echo instead: it raises the delay and reverb wet sends
together (the reverb is the hall above). All blobs spawn at one fixed
size; there is no size knob any more.
There are no ghost trails behind moving blobs any more either.

## Knobs, buttons and worlds

Knobs are read through `panel_enc()` (role through the panel table's matrix
encoder, as calibrated): reading them by role number instead shifted every
knob after ALGORITHM by one position, so the hardware PRESETS knob drove
KNOB 4's function. That bug is fixed and bench-verified per knob.

No knob has a permanent label on the screen. Each one answers at once, and says
what it did in one short word in big pixel letters at the bottom of the screen
for 1.5 seconds (`gm_say()` in `geomode.c`, a 4x5 font,
white on the black sheet). Only a hand turning a knob says a word: buttons say
nothing, and blobs meeting, feeding or making mud say nothing. Every word is
one fixed size by length (letter size never encodes a knob's value: PENTA is
not smaller than DORIAN). On a knob with a range the word steps through an
in-between word:

- SELECT: tempo, 40 to 240 BPM in steps of 2, shown as a number at the bottom
  (pixel digits). Spawn speed follows it (120 bpm is the
  old middle speed) and the REC loop is two bars (8 beats) at that tempo:
  480000/bpm ms, so 4 seconds at 120 bpm (the ticker still ticks one bar). Event times are stored as ms at
  the tempo when recording started (`gm_loop_bpm`) and scaled by
  recorded/current bpm on playback, so turning SELECT after recording
  hastens or slows the whole loop proportionally rather than moving the
  bar window over fixed times. Faster fields fade sooner by the
  same factor.
- ALGORITHM: the world: CAROUSEL (shapes glide to the nearest free
  slot on a slowly turning ring around the centre — no crossing the
  ring, and merges there need a deep overlap, so it stays calm),
  BOUNCE (the first
  build's straight slides; every automatic note (wall hits in both moving
  worlds, merged chords and sparkle blips) is retuned by `gm_harmonize()`
  to the nearest I or V of the lowest held (or most recent) player note),
  or NONE (no interactions
  and no wall notes: one large still shape at
  the centre, replaced by the next key; the boot world). A discrete choice, fixed size.
- KNOB 1: the active FX effect's dry/wet intensity (`gm_fx_int`; no word, just a
  1-pixel white bar near the bottom with both end pixels always lit and
  the fill between them proportional to the intensity;
  96 = as designed; the filters ride at full share across their whole
  cutoff range with resonance linked inversely below 70%, the rest fade
  to still at 0 and push past designed at 127). Twisting it while the FX
  mode is off switches the first effect (LOW) on, so the dial never does
  nothing. Shapes are locked at the smallest size (40% of the base radii;
  the size knob is retired at the player's request).
- KNOB 2: echo (wet delay + reverb level): QUIET, ECHO, ECHO!.
- KNOB 3: the cellular rule dial
  (0..255, starting at the FX mode's preset; no word names it,
  and new rows compute onwards from the last known row). Twisting it
  while the FX mode is off wakes the sheet on its own (`gm_ca_on`: the
  sheet shows and scrolls, no effect sounds); cycling FX back to NONE
  clears the wake along with the sheet. SCL steps the scale.
- KNOB 4: the key, centred on C: its offset runs -5..+6 semitones (0 at boot,
  wrapping through G), so it transposes down as readily as up; words say
  C MAJ, B MAJ, A MIN and so on at the fixed size.

No said word contains a W (the 4x5 W glyph reads as H): the words are TURTLE
and TONE where an earlier build said SLOW and WHOLE.
- PRESETS: the one sound for every key: ROUND (sine), PLUCK (triangle, the
  boot sound), TINE (FM6 tine EP, replacing the harsher FM bell), DREAM
  (soft pad), SINE (analog sine key), PWM (analog PWM strings) or STRINGS
  (analog strings), applied identically to
  every track by `gm_apply_family()`. Every blob pops when it changes.

Buttons: PLAY stops or starts the REC loop (paused in state 3, resumed
from the top of the bar, the recording kept; the REC light blinks slowly
while paused, PLAY's green LED is on while it plays (or while the rain
plays) and its red while paused); with
no loop recorded PLAY toggles the gentle rain instead (the toy playing
by itself: it rests while a hand plays and returns after 8 seconds
quiet) and never sounds a note itself,
whatever SEQ is doing, ARP cycles the arpeggio mode (UP, DN, UPDN,
RND, OFF) over its own set only: a SAVE-frozen chord, EDIT pokes until
their gate ends, and the REC loop's keys. Keys under the hands are
isolated from it — they sound direct as a melody over the arp and never
enter or steer the pattern — and the REC loop bends to the arp —
`gm_loop_poll` rests its triggers and the loop's own keys are worked
through the pattern on their own tracks at full velocity, one note per
quaver on the ticker grid, the ARP light on while it runs
(frozen/poke steps ride the background track at 55 as a quiet layer, one
at a time, each with its blob, stepping pitch by pitch from the last note
played so notes joining or leaving the set never restart the pattern,
and resting on any pitch already ringing from a hand or the frozen
chord instead of doubling it; wall bounces never come through
`gm_trigger`, so they still sound on their own),
SEQ cycles the kick pattern off / every beat / bossa
(1001001000101000 spread over two bars, hits on semiquavers
0, 6, 12, 20, 24; synthesized in fx.c from
`gm_kick_trig`, scheduled by due time so a tempo change never fires it
early, independent of the loop; its light flashes for 120 ms on each
kick while it runs; a tempo change always skips the upcoming kick,
publishing the next hit after it instead),
FX cycles seven
cellular sheets under the paint, each with a fixed master effect (rule 110
with a resonant 4-pole low-pass (KNOB 1 sweeps it exponentially from
66 Hz to 15 kHz at a constant ratio per unit, coefficients glided per
block and ramped per sample so turns sweep instead of stepping;
resonance easing up as it darkens), rule 30 with a phaser,
rule 101 with tape flutter, rule 126 with mild distortion, rule 90 with a
vowel (formant) filter, rule 45 (fresh random seed each tap) with a
sample-hold crush, rule 150 with a tempo-locked stutter (a descending
sawtooth velocity each step — full at the head, silent at the tail,
reset smoothed over ~1.5 ms; KNOB 1 picks the step — quarter, eighth,
semiquaver, 32nd of SELECT, synced to the fm1_ms grid; square-gate and
slice-repeat forms before it were replaced on request. In GEOMEUSIC
the echo sends sum after the FX layer in `perf_master`, so repeats
ring out past the stutter chops; in LOW mode the wet signal takes the
same low-pass first, or full-band echoes leak straight past a buried
dry signal); `gm_fx_mode`
in fx.c, its share gliding so a switch does not click; KNOB 1 drives the
low-pass cutoff and the vowel's three formants across their whole ranges
and pushes depths past their designed points, so the low-pass
can pass or swallow everything and the formants walk i-e-a-o-u as
they sharpen), SCL steps to the next
scale (it used to flip the world; that trick is gone), ENV cycles
the note envelope's DEC/SUS/REL (the attack stays the family's; DEC and
REL are times, index 0 = 1 ms to 127 = 10 s): SHORT
staccato per family (ROUND/TINE {24, 22, 40}, PLUCK {55, 30, 55}, DREAM
{70, 35, 60}) with the attack forced to 0, MID {60, 55, 88}, OPEN
{85, 110, 102}, then OFF
restores the family's own (`GM_ENV_OVERRIDE` beside `GM_FAM_ENV` in
geomode.c; `gm_env_apply()` writes it to every track at once, so notes
already ringing bend with the switch; TINE is FM6, whose patch envelopes
ignore the track ADSR, so there the mode rides the MEG macro instead —
`GM_ENV_MEG` shifts every operator's rates in `fm6_sync`), LFO toggles a tempo-locked (two
sweeps a bar, triangle)
dry/wet LFO over the active FX effect between per-effect low/high
shares (LOW 25-100%, vowel 30-100%, distortion 25-100%, stutter
20-100%, phaser/flutter/crush 0-100%; `GM_LFO_LO/HI` in fx.c),
GLO is free (display
paints and shapes cycle by themselves, at half the old GLO speed),
SAVE holds the chord and nothing else (pitches under your fingers are
snapshotted into `gm_hold_note` and moved to the background track at
velocity 80, so they keep ringing on their own layer after you let go
— hands, loop and arpeggio steps then never touch their voices
(`gm_note_held` reads hand-held and frozen pitches alike, so loop and
wall retriggers rest on them too, and sparkle blips never start — or
release — on a frozen pitch) — while polygons carry on moving and
spawning as usual; its HOLD/GO words say which way it went; releasing
SAVE stops the held notes, HOME stops them too), EDIT writes a fresh
random sequence into the REC loop (`gm_loop_randomize()`: 9 to 13 notes
over the two bars on the quaver grid, a random walk near the middle keys, lengths of one
to three quavers, now and then a harmony note) and restarts the loop
from the top, so pressing it while the loop plays replaces the sequence
outright, HOME stops every
sounding note (held keys, tapped blobs, the blip), clears every blob and
clears the loop, and nothing else (it used to spawn a splatter per blob while
iterating the slots, leaving stray droplets and resetting transpose and
freeze), REC records two bars at the SELECT bpm and loops it, held lengths
included (a release closes its event in `geomode_keys()`; a note still
held at the end is cut there by `gm_loop_finish()`, and playback
gates are clamped to the loop's remainder; auto blobs are
never recorded into it),
and OCT-/OCT+ transpose by two semitones with a squash so the change is visible.
Buttons that pick a mode say its word (FX, SCL, ARP, ENV, LFO, GLO, SAVE
and EDIT do); PLAY, REC, SEQ, HOME and the OCT buttons stay silent.
Saying a word clears the bottom cells' signatures so they repaint at once, and
so does the word expiring, which leaves no ghost.

## The screen

Same renderer as the first build, new paint. The FM-1 has no frame buffer:
`geomode.c` draws a 60 x 60 grid of cells, each 4 x 4 screen pixels. Shapes are
flat polygons rasterised by scanline edge crossings into a coverage mask per
cell (the solid-cell shortcut intersects all four row spans, so no row is
painted outside the polygon, and each shape carries a 1-pixel black outline
in a stamped edge mask; pixel words carry a 2-pixel one, drawn over their
echo trails); a 32-bit signature per cell hashes the masks
and packed paint amounts, so unchanged cells cost nothing. Changed cells are packed into exact runs and blitted
in strips into `gfx.c`'s `cv_px` while the last strip goes out on SPI. There are 24
slots (all of them real blobs now, no splatter or ghosts; a spawn evicts the
oldest blob when full).

The white Lissajous curve of the first build is still computed from a six-harmonic
DFT of the master output (256 display points, the last joined back to the
first so the loop closes), and drawn over the top of the paint as an invert
overlay: each covered pixel is blended toward its inverse
by loudness (35/65/100%), so the line is white over the black sheet, the
complementary colour over a blob, and faint when quiet. Over paint and
over a cellular FX sheet the line instead takes the DIFFERENCE with a
natural tone that steps once per half note at the SELECT tempo through
ketchup (205,32,24), mustard (217,165,25), sapphire (15,82,186) and
white: difference throws back the per-channel distance between sheet
and tone (black where they match, saturated wild colours where they
differ), at full strength on bare cellular pixels. On the plain black
sheet it stays the loudness invert. There is no auto-fit
scaling any more: the gain is the fixed base (`GM_FIXED_SCALE`, 28 in tenths
of a Q12 unit = 0.7x) times a key factor from a rolling window
of the last 3 manually triggered keys, weighted 1:2:3 toward the newest:
0.7x at the lowest key to 10.0x at the highest, easing a quarter of the way
per frame so size glides instead of popping. High notes draw small at fixed
gain, so this gives them back their detail; loud chords still overflow the
edges. An auto-fit gain (fit from each frame's extremes, then smoothed
extremes) was tried in two versions and removed at the player's request to
see the raw effect; it can be restored from the backups. The figure still
rotates in phase steps.
Smoothing since then, in small steps: harmonic
coefficients follow at 1/32 per frame, the DFT window is 1024 master samples
(the ring in `audio.c` grew from 512 to 1024 entries; bin normalization
/8192 keeps the same scale at the fixed gain) with bins computed on the
128-step interpolated sine instead of the 64-step table, the brightness
level is smoothed at 1/8 before thresholding, and the quiet-tail coefficient
decay slowed from 1/4 to 1/16 per frame. That is about 6k multiply-adds per
frame for the DFT, still negligible next to the audio render (bench about
2.9x real time, no starved halves). Backups in `..`:
`geomode.c.pre-tweak2.bak` (auto-gain, raw extremes),
`geomode.c.pre-noscale.bak` (auto-gain, smoothed extremes),
`geomode.c.pre-avg.bak` (fixed gain, 256 window),
`geomode.c.pre-smooth3.bak` + `audio.c.pre-smooth3.bak` (fixed gain, 512
window, 1/8 coefficients), `geomode.c.pre-keyscale.bak` (fixed gain, no key
factor). The sheet under everything
is black at boot; the FX button replaces it with a cellular
automaton (preset rules 110, 30, 101, 126, 90, 45, 150 on the 120-cell
row, edges wrapped; six rows are born per beat on the absolute tempo
grid — one per dotted quaver, 24 a second at 120 BPM, the same grid as the
ticker squares and the SEQ kick — via `gm_ca_tick()`, whatever the
hands are doing (a word said while a step's repaint is queued debuts one
paint late instead, so the two never stack); it used to step on note triggers, which copied the
whole sheet and forced a full repaint on every note and wall hit.
Rows live in a ring (`gm_ca_head`), so a step writes one row instead
of shifting 120, and the paint signatures carry each cell's CA bit
and row colour, so only cells the pattern actually changed repaint.
KNOB 3 dials the rule 0..255 and reseeds the last row at random on
each turn (absorbing rules like 0 and 255 would otherwise brick the
sheet at all 0s or all 1s), onwards from there; each row keeps the
palette index of the colour register that bore it (register mod 21
into `GM_PAL`, the one table for sheet, scope and paints alike), so a
new colour settles in from the bottom and takes over the sheet row by
row. The first FX tap pre-rolls 110 steps so the sheet starts
patterned, in the current palette's red (the register parks on the red
paint's entry); later FX taps keep every row and colour and change only
the effect (and the ink of rows yet unborn); the eighth tap is NONE —
plain black sheet, no effect, the CA stops ticking — and the tap after
that brings the kept sheet back whole; KNOB 1 at zero also turns any
effect effectively off),
and fading paint blends
against the pattern just as it blended against the black. Along the very
bottom edge, eight 2-pixel squares
(one cell each) tick through the quavers of the bar in the paint colours
(red, yellow, blue, orange, green, purple, red, yellow), free-running on
`fm1_ms` at the SELECT bpm and always looping, REC or not: the current
quaver is full colour, quavers already passed this bar are at 55%, ones to
come at 25% (`gm_tempo_poll()` clears the bottom row's signatures when the
quaver changes). Tap REC when the first square lights and the loop starts
on the bar. The pixel words are drawn over everything, so the layers back
to front are: sheet (black or cellular), paint, Lissajous (invert), tempo ticker, word.

## Memory and speed

Five tracks as before. Removing the circle half-width table freed about 4.6 KB of
RAM, which pays for the bigger shape records and the 24-slot row masks. The 5.35 strip
(eleven engines, the screen, Rainbow mode, the sample data) took the rest; a build
reports:

```
image 166620 B; RAM .data+.bss 85372 B of 98304; pool 160104 B of 344064
package build/geomeusic.fwsc 610086 B
```

(Package size is padded to the flash slot; the image is the number that fell.)

In `fm1-live` at 3.5-4 seconds with six bench keys, `FM1_LCD_TIMED=1` put 31% of
the run on the wire (1245 ms of 4000 ms), about the same share as the first build
(32%). `--bench 5000` with the same keys ran 2.4-2.6x faster than real time with
no starved audio halves. Audio peak in a bench recording with keys every
400 ms is now about 7653 (it was pinned at 1224 by the old small-ears limiter
cap, removed at the player's request: MASTER is full-range and the limiter
ceiling is the stock LIM_T).

The paint pass earned its keep in a later round (measured as executed
instructions in `fm1-live`, `FM1_BENCH_ROUTES=1`, 20 s scenario with the
sheet up and keys every 260 ms): the scope DFT decimated by 4 (its bins
1–6 of a 1024-sample window sit at 43–258 Hz, so 256 block averages give
the same bins) and drawn only on paint frames; per-cell fast paths in
the composite (an empty cell or a fully covered one is a run of stores
of a precomputed packed colour); empty-cell signature table; and dirty
row/column ranges in `gm_paint`, so untouched rows and columns are not
even scanned. Together with the grid-ticked CA sheet above that took the
scenario from 3.40 G to 1.92 G executed instructions and the idle-skipped
cycle share from 25% to 56%, with no starved audio halves. The last and
largest step was the cell size: `SXN` in geomode.c went from 2 to 4, so
the whole scene renders on a 60x60 cell grid (4x4 screen pixels a cell)
instead of 120x120 — a quarter of the cells for the signature scan, the
rasteriser and the composite to touch, with radii, spawn field and
velocities rescaled to keep their screen proportions (flip `SXN` back
to 2 for the full-resolution scene). The scope draws at full
resolution (a 1 px line on the 240x240 bitmap; `GM_SC_HALF` set to 1
gives the chunkier half-resolution line and was worth about 0.2 G) and
its dirty rows/columns include last frame's footprint, so a
contracting figure repaints where it was instead of leaving rings
standing. Ablations on the half-resolution-line build (1.66 G) price
the remaining sets at roughly: audio, physics and the main loop all
together about 0.94 G (what is left with the paint pass switched off),
the paint pipeline (signature scan, raster, composite, strip copy,
blit) about 620 M, and the scope's draw plus the repainting it dirties
about 427 M (the two paint numbers overlap on scope cells); the 1 px
line adds about 196 M to the scope's share. The rasteriser on empty
rows priced out at nearly nothing and was left alone. Note events
from the frame thread are queued to the audio block
(`gm_drain_events` in geomode.c, drained at the top of `mix_block`):
calling the note functions from the frame thread used to rewrite
voice state under the audio ISR's render, which came out as loud
clicks on the hardware when several notes landed together, something
the emulator's scheduling and bench levels never reproduced.

The December 8 round attacked the sluggish corner (CA sheet, bounce
world, full field) under the emulator's STRICT timing (interpreter,
measured cycle weights, timed LCD, loop skipper off), the closest
numbers we have to the unit. The same scripted scene (FX on, all 27 keys
staggered in and released to bounce) went from 36 to 46 paints a second,
the paint itself from 20.9 ms to 13.6 ms of weighted cycles, and the
wire load from 26.2 KB to 18.8 KB per paint (56% of the run on the wire
at the old clock, 23-27% at the new one). In the order they paid: the
LCD wire runs at 30 MHz instead of 12 (`LCD_BAUD` 1 in `lcd.c`; the
panel still wants its hardware check at the faster clock); the main
loop's 15 ms frame spin now also ends when the next paint comes due
(`gm_paint_due`), where before the 16 ms paint gate against the 15 ms
floor quantized paints to every second turn, 30 ms apart, whatever the
paint cost; cells a shape covers completely no longer repaint when a CA
step scrolls the sheet under them (their signature skips the sheet term;
opaque paint hides the sheet, scope ground included); the composite
gained a multi-blob full-cover fast path and its slow path walks shape
masks by set bits, with scope, ticker, word and bar as separate passes
over the pixels they touch; the scope redraws every other paint frame
(smoothing 1/16 to keep the time constant) and its cell masks are read
once in the signature scan, inside the line's per-row ranges, instead of
twice; collisions run at paint cadence; the physics pass is skipped on
iterations where no millisecond has passed; and the editor, OTA,
master-pot and battery polls run at 1 kHz instead of every spin. The
emulator's fast JIT mode is not evidence either way: its loop skipper
jumps idle polls in large steps and its bench instruction total counts
requested chunks, not executed work. To re-measure in a later session:
`tools/perf_scenario.py` prints the scripted scenes (fullfield, light,
stress), and `GM_PERF_TRACE` in geomode.c (off by default, zero cost
when off) fills `gm_perf[]` with paints, cells, blit bytes and paint
ticks for the emulator's `FM1_DUMP` to read.

Two transition bugs came out of the hardware test of that round: leaving
NONE now shrinks its oversize centre blob back to normal size (and gives
it a bounce velocity), and entering BOUNCE from CAROUSEL gives
carried-over blobs a velocity (carousel zeroes vx and vy every frame, so
they sat still forever). Movement also accumulates its sub-step
remainders now (`fx`/`fy` in `gm_shape_t`), so slow blobs drift at any
turn cadence instead of truncating to a standstill on 1 ms turns.

## Trying it

Build as in the README, then:

```sh
cd ../fm1-emu
FM1_BENCH_KEYS='700:14,900:23,1100:32,1400:18,1700:27,2000:36' \
  cargo run --release -p fm1-live -- --fwsc ../geomeusic/build/geomeusic.fwsc --shot 3500 --lcd-only
```

Key ids there are matrix ids: 14 is the first red key, 23 the first yellow, 32 the
first blue. `work/lcd.ppm` is the panel at 3.5 seconds. With no bench keys the
sheet stays black and silent (the auto rain is off at power-on; press PLAY,
matrix id 12, to turn it on and watch mixing and merging).
