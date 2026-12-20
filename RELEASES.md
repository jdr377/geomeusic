# GEOMEUSIC releases

Versions are plain numbers: 1.0, 1.1, 1.2 and so on. A bigger change bumps the front number and starts the back
at 0 again (2.0, 2.1 ...).

The list below starts at 1.0 (December 11, 2026): Paint Blobs is the whole toy now, so the numbering restarted
there and dropped the friend names. The older entries keep the scheme they were released under (whole numbers
named after friends, A Axolotl to E Elephant, with every release since 5 as 5.1, 5.2 ... up to 5.37). They stay
as the history they are; nothing is renumbered. Releases 1 to 3 in that history were numbered later, counting
back from the tour videos on the website.

## Making a release

Add a section at the top of the list below, in the same form as the others, and push. `tools/releases.py check` makes
sure the number comes next and the date is in order. The workflow then puts the number on the toy (hold HOME), the
website, the installer and the browser version, and makes a GitHub release with the FM-1 packages.

## 1.2.1 · December 21, 2026

- The snare is about 6 dB quieter with its top end rolled back near 3.5 kHz, so the built-in speaker does not hiss over the mix.
- Drive (FX 4) now runs through two asymmetric clipping stages and a warm cabinet filter so single notes crunch clearly.
- On Stutter (FX 7), KNOB 1 sets six bar-locked speeds (1, 2, 4, 8, 16 and 32 cycles per bar, with 0 dry); on Ring Mod (FX 8), KNOB 1 sweeps carrier pitch from 40 to 1,523 Hz (0 dry). On both, LFO breathes the effect depth in and out on the bar.
- FX adds three more modes (eleven in all): Wavefold, Stereo Jet Flanger and Lo-Fi radio/vinyl, each with its own glyph and cellular rule. The shortest ENV setting is about a third longer on both ANALOG and FM6.
- Bounce with a cellular sheet runs faster on the FM-1: cached LCD row windows, tighter dirty runs, 32-bit cell copies, hot audio kernels and tables in SRAM, and a non-blocking standalone USB retry that drops the 25 ms hitch every second.

## 1.2 · December 21, 2026

- KNOB 1 on the filter starts in the middle now: turn left for resonant low-pass, right for resonant high-pass. FX adds a stereo ring modulator (eight effects in all), and the six-stage phaser sweeps down into the midrange.
- Neon is the default palette, including the startup splash. Changing a cellular rule on KNOB 3 seeds a sparse random row, and the sheet keeps one steady ink instead of shifting every twelve rows.
- PRESETS has sixteen sounds now, adding Acid, Brass and Wind. All seventeen scales sit near the same middle register, and KNOB 4 walks the circle of fifths instead of stepping by half-steps.
- SEQ adds a synthesized snare on beats two and four (or beat three on bossa and heartbeat) and fixes the pop at the end of the heartbeat kick loop.
- Long-press ARP to switch between eighth and sixteenth notes; each step pans with its key. Wider stereo runs through the keyboard, wall bounces, blob merges, chorus, echoes, hall, effects and snare wires, while OCT− and OCT+ move only newly played keys.
- LFO cycles through six speeds (1, 2, 4, 8, 16 and 32 per bar) before turning off. Turning KNOB 2 right into the hall trails the sign to the bottom right, matching the echoes on the left.

## 1.1 · December 13, 2026

- Tap SEQ where you want beat one. Change kick patterns and they stay in time. Turn it off and tap again to start somewhere new.
- SAVE holds the notes just as you played them. Each tap after that takes the chord through high, medium, low and off.
- Turn ALGORITHM right from the still center for Weave. Shapes cross on a turning path and shrink away on their second lap.
- Try the 13 presets in headphones. Low keys lean left and high keys lean right. Turn KNOB 2 left for stereo echoes, right for a bigger hall.
- GLO has eight palettes, including Cube. KNOB 3 changes one row of cells at a time. The sound curve follows both channels and keeps its loops on loud chords.

## 1.0 · December 11, 2026

- Plain numbering from here: versions are just numbers now (1.0, 1.1 ...), no friend names. The 5.37 below was
  the last of the old scheme. This release package answers as FM-1_37710 (our 377 part + the version digits,
  as since 5.37).

## 5.37 · Elephant · December 10, 2026

- Our own identity now: release packages answer as FM-1_377 + the version digits (5.37 is FM-1_377537;
  SMK-37 builds carry the same 377). The old scheme made 5.36 answer as FM-1_9536, inside OberVave's
  FM-1_95[3-9]0-9 range on the Firmware Hub, and their 3.6.1 had shipped with that very number.

## 5.36 · Elephant · December 10, 2026

- Paint is cheaper in the busy corner. In the emulator's strict-timing full-field scene the worst paint
  fell from 58.9 to 36.4 ms, and a steady paint from 1.69 to 1.56 ms. The picture is the same: all 43
  golden renders unchanged.
- The FX modes read their panel inputs once per 32-sample audio block now, instead of dividing by
  KNOB 1 and the tempo every sample in phaser, flutter, and stutter. The master path's measured cost
  is down 18% against its budget.
- The word outline, the tempo ticker row, and one-cell gaps between LCD strips no longer redo the
  same work on every paint.

## 5.35 · Elephant · December 9, 2026

- The other eleven engines, the Felucca screen and Rainbow mode are out of the tree. Paint Blobs only ever
  played ANALOG and FM6, and it takes every frame, so the rest was weight in every build: the image goes
  from 457,692 to 166,620 bytes, RAM from 95,116 to 85,372 bytes, the pool from 269,968 to 160,104 bytes.
- Sounds saved by older firmware still load: old FM6 is FM6, a dropped engine's sound plays as ANALOG and
  its motion on the engine values goes. The sample slots and the MENU editor commands are gone (unanswered).
- The autosave no longer restores an old Felucca session over Paint Blobs' boot sounds: an upgraded unit
  used to play the saved session's engines until PRESETS was touched.
- The browser build is Paint Blobs only (there is no Felucca screen to switch to), and the ten language
  builds are gone with Rainbow mode.
- `tools/bend/` holds a Bend model of the paint mixing, with the saturation law proved. It runs on this
  machine only; the C still answers to the emulator bench and the golden renders.
- The power-on hello is the toy itself now: blobs spawn in the BOUNCE world, the cellular sheet wakes,
  the Lissajous draws from the scope's own sums, and GEOMEUSIC is said in paint at the end, all in the
  first second and a half. The toy still boots on a black sheet.
- ROUND is polyphonic now like every other family (its SUB BASS preset is mono: legato slid the loop's
  notes away under a hand on the same track).
- SAVE steps the frozen chord's volume down each press: HIGH, MED, LOW, then GO lets it go. The steps
  are 6 dB apart and the level glides instead of jumping, so a quiet chord can sit under what you play next.
- Changing PRESETS no longer loses the SAVE-frozen chord. The preset load used to panic the background
  track; now the chord is re-voiced on the new family at its stepped volume.
- The pixel words are one consistent five-wide font now. MED and LOW read as themselves instead of HED
  and LOH, and long words shrink a little to fit.
- The words themselves are gone now: every word the toy says is spelled in Accelerando glyphs,
  encoded with their tokenizer (HIGH is three glyphs). The crash, UBOOT and update screens stamp
  the same glyphs. Numbers are octal: tempo 240 reads 360.
- Resonance is damped a step further wherever the toy introduces it: the families' filter resonance
  is scaled down, the LOW effect's resonant stage lost its extra edge, the vowel is damped harder,
  and SPIN's feedback is down. Peaks ring less and settle faster.
- The output has a hard ceiling at -3 dBFS after the soft clipper. The limiter already held steady
  peaks near -6 dBFS; the ceiling catches fast transients that slip through its attack.

## 5.34 · Elephant · December 9, 2026

- The REC loop no longer cuts the SAVE-held chord. A loop note on a frozen pitch pops its blob and
  makes no sound, as before, but its gate used to note-off track 4, where the frozen chord lives.
  The chord died a gate-length later, note by note across a recorded chord. Silent blobs now
  release nothing.
- Held and SAVE-frozen notes follow SCALE, KNOB 4's root and OCT transpose now. They kept their old
  pitches while new presses played the new scale. The REC loop already followed, since it stores keys.

## 5.33 · Elephant · December 9, 2026

- The cellular sheet scrolls half as fast again: six rows a beat (doubling to eight cost too much paint:
  steady paints fell 53.5 to 46 a second; at six they hold 49.5).
- A word said while a sheet step's repaint is queued, or due within the next paint, debuts one paint
  late instead. The step and the word strip never land on the same paint.

## 5.32 · Elephant · December 9, 2026

- The vowel's resonance eases down once more (damping 3584; the cascaded peak at a formant is about 21x
  now, against 41x at 2560 and 455x at the old single-stage setting it was clinging to).
- GLO gains a fourth scheme, BW: strictly black and white, no greys anywhere (dead CA cells are black,
  the Lissajous flips pure black/white to contrast, echo-word trails turn off).
- Turning the CA rule dial no longer flashes its number on screen. It meant nothing to anyone.

## 5.31 · Elephant · December 9, 2026

- The vowel's resonance eases down a touch more (damping 2560), and the vowel now drifts by itself:
  a tempo-locked triangle over two bars shifts the formants +-32 around the knob's vowel.
- The bossa pattern stretches over two bars instead of one. It felt twice as fast as it should.

## 5.30 · Elephant · December 8, 2026

- Two more sounds join PRESETS from the analog engine's own list: PWM (soft PWM strings) and STRINGS.
  Seven families now, a handful of table bytes each.
- SEQ cycles three kick patterns now: off, every beat, and bossa (hits on semiquavers 0, 3, 6, 10, 12 of the bar).

## 5.29 · Elephant · December 8, 2026

- The vowel fit stopped shrieking: with the cascaded stages its damping went from the old single-stage
  setting (kk 768) to 2048, so the throat stays without the screech.
- A fifth sound joins PRESETS: SINE, the analog sine key already in the firmware. No bell in it anywhere.
- SPIN beefs up: deeper allpass sweep, feedback around the chain for resonant peaks, a touch faster.

## 5.28 · Elephant · December 8, 2026

- Changing tempo no longer retriggers the kick: the upcoming beat is always skipped, and the kick resumes
  on the beat after it at the new tempo.

## 5.27 · Elephant · December 8, 2026

- Shape tops no longer chop off when they enter a cell row below its first pixel centre: the rasteriser's
  row test now looks at the row's last centre too.
- The vowel filter cascades each formant through a second band-pass stage, for a throatier 4-pole vowel.

## 5.26 · Elephant · December 8, 2026

- LOW's curve is exponential again (400 Hz near knob 42, the wide sweet spot back), now with per-sample
  coefficient ramps over the 4-pole cascade, so turns sweep zipper-free instead of stepping.
- CRUNCH eases into its top end instead of jumping there: quantizer depth ramps and the wet trims back.
- DIRTY drives harder (1.7x into the tanh at the designed point, with a slight bias for asymmetry).
- REC records two bars now, and EDIT's random sequence spreads over both of them.

## 5.25 · Elephant · December 8, 2026

- LOW is a 4-pole filter now (two cascaded SVFs), its cutoff linear in Hz from 66 Hz to 15 kHz under KNOB 1,
  and the coefficients glide per block. The old exponential map stepped audibly, worst past its old designed
  point. Resonance keeps its old linked curve.

## 5.24 · Elephant · December 8, 2026

- The SAVE-held chord plays at velocity 80 now instead of 50. It carries better over the picture.
- The SEQ light flashes on every beat while the kick runs, so its home is easy to find.

## 5.23 · Elephant · December 8, 2026

- Polygons go back to a 1-pixel black outline. Words keep 2 pixels, now on their top line too:
  the word box widens by 2 pixels so the outline is not clipped there.
- Echo-word shadows now fall under the word's outline instead of painting over it.

## 5.22 · Elephant · December 8, 2026

- The black outline is 2 pixels now, on polygons and words alike.
- Spawned polygons roll a random palette colour outright, and the mixing game spawns pure primaries only.
  Mud is no longer seeded straight into the field, so BOUNCE stops collapsing to brown and green.

## 5.21 · Elephant · December 8, 2026

- Polygon edges are exact now. The solid-cell shortcut used spans from neighbouring rows and overpainted
  whole rows at shape tops and bottoms; it takes the intersection of all four row spans instead.
- Every polygon and every pixel word wears a 1-pixel black outline.
- Cost measured in the full-field scene: about 44.5 paints a second, against 45.2 before.

## 5.20 · Elephant · December 8, 2026

- The first cellular sheet opens in the palette's red now (rule 110), whichever way CA is woken.

## 5.19 · Elephant · December 8, 2026

- SHORT on PLUCK and DREAM gets a longer fall and more sustain (55/30/55 and 70/35/60). ROUND and TINE keep theirs.
- OPEN pulls back from a 10-second release to 102 (about 1.6 seconds nominal), and TINE's rates slow less.

## 5.18 · Elephant · December 8, 2026

- Keys played while the arpeggio runs no longer enter its pattern. The arp works the SAVE-frozen chord and
  the REC loop on its own, so a melody can sit over the top.

## 5.17 · Elephant · December 8, 2026

- SHORT on DREAM gets its transient back: the attack is forced to 0 there, with the sustain nudged from 18 to 22.
- The toy boots in the NONE world now. Turn ALGORITHM for carousel or bounce.
- Every spawn rotates randomly through all seven paints, mud included. Colour is no longer tied to the key.

## 5.16 · Elephant · December 8, 2026

- SHORT was too short at 0/0/0. It is 24/18/40 now: a brief ping with a little body left.
- TINE heard none of ENV before, because FM6's patch envelopes ignore the track ADSR. The mode rides the
  MEG macro there now, shifting every operator's rates.
- With the effects off, twisting KNOB 1 switches LOW on, so the dry/wet dial never does nothing either.
- Buttons make no sound of their own any more. The little feedback blips are gone; blobs still sparkle when they meet.

## 5.15 · Elephant · December 8, 2026

- The knobs swapped jobs: KNOB 1 is the effect's dry/wet, KNOB 2 echo, KNOB 3 the cellular rule and KNOB 4 the key.
- With the effects off, twisting KNOB 3 wakes the cellular sheet on its own, so the dial never does nothing.
  Cycling FX back to NONE turns the sheet off again.
- ENV's values were backwards: SHORT is 0/0/0 now, fast as the table goes, and OPEN's release is 127, a long tail.

## 5.14 · Elephant · December 8, 2026

- ENV cycles the note envelope now: SHORT (staccato), MID, OPEN (long notes), then OFF for the sound's own
  envelope. The three sets of values live in `GM_ENV_OVERRIDE` in geomode.c.
- EDIT throws a fresh random sequence into the REC loop and plays it from the top. Press it again while the
  loop plays and you get a new one.
- The LFO sweep runs twice as fast: two sweeps a bar instead of one.

## 5.13 · Elephant · December 8, 2026

- The LFO button now sweeps the active effect's dry/wet mix on the tempo grid (one bar per sweep, triangle),
  between per-effect low/high ends you can tune in fx.c: LOW, distortion and stutter keep a floor so the
  trough still colours, phaser, flutter and crush sweep full.

## 5.12 · Elephant · December 8, 2026

- Frozen chord notes last now: sparkle blips and the arpeggio's own lane-release no longer cut them off
  when they land on a frozen pitch.

## 5.11 · Elephant · December 8, 2026

- The SAVE-frozen chord now lives on its own layer at half volume (the background track), so hands, the REC
  loop and arpeggio steps no longer fight it; loop and wall retriggers rest on frozen pitches too.

## 5.10 · Elephant · December 8, 2026

- The arpeggio rests on notes that are already ringing from your hands or a SAVE-frozen chord instead of
  doubling them on the background track, so it no longer disrupts held notes (its pattern still advances).

## 5.9 · Elephant · December 8, 2026

- SAVE no longer freezes the picture: it holds the chord only, and polygons keep moving and spawning while
  it lasts. The arpeggio steps pitch by pitch from the last note played, so hands joining or leaving the
  chord no longer restart its pattern.

## 5.8 · Elephant · December 8, 2026

- SAVE's freeze now clears the screen while the chord rings: the polygons leave when it goes on and none
  spawn until it is released (notes still sound, and the arpeggio still works the frozen chord over the
  clean sheet). The arpeggio's own voices are protected from being shed, so a hand bossing in no longer
  cuts its notes off.

## 5.7 · Elephant · December 8, 2026

- The arpeggio layers over your playing instead of replacing it: held keys and a SAVE-frozen chord sound
  direct as always and join its pattern, EDIT pokes feed it too, and the REC loop bends to it — its own
  notes are worked through the pattern on their own tracks at full velocity while its playback rests.
  Wall bounces still sound on their own, and it no longer cuts off a sparkle blip sharing its track.

## 5.6 · Elephant · December 8, 2026

- ARP works the notes you are actually playing now: pressing it cycles UP, DN, UPDN and RND over your held
  keys (and any chord frozen with SAVE), one note per quaver, instead of rostering through the keyboard.
- SAVE freezes the chord under your fingers as well as the picture: let go and those notes keep ringing
  for the arpeggio to work through, and HOLD/GO still says which way it went.

## 5.5 · Elephant · December 8, 2026

- LOW rings more now (less damping) and sweeps exponentially with its designed point at 400 Hz, so the sweet
  spot is a wide stretch of KNOB 3 instead of a hunt. ARP turns the arpeggio on: held keys in turn, or a walk
  up the keyboard, one note per quaver. SAVE says HOLD or GO when it freezes and frees, so a frozen field
  never reads as broken again.

## 5.4 · Elephant · December 8, 2026

- LOW mode filters the echoes too now: they summed after the effect, so full-band delay and reverb leaked
  past a buried dry signal. PLAY's green light works (green while the loop or the rain plays, red while the
  loop is held stopped), and with no loop recorded PLAY starts and stops the gentle rain instead of doing
  nothing.

## 5.3 · Elephant · December 8, 2026

- Two stuck-polygon bugs fixed: leaving NONE shrinks its big centre shape back to normal size, and switching
  from CAROUSEL to BOUNCE gives the shapes still on the ring a velocity again (carousel zeroes theirs every
  frame, so they sat still forever). Slow shapes keep their movement fractions now, so they drift properly
  at any frame pacing.

## 5.2 · Elephant · December 8, 2026

- Paint Blobs runs faster in a full field: the screen wire runs at 30 MHz instead of 12, painted cells survive
  the cellular sheet scrolling under them, and paints no longer wait for every second frame turn. In strict
  emulator timing the cellular scene with every key bouncing paints at 46 frames a second, up from 36, and
  each paint takes a third less time.

## 5.1 · Elephant · December 8, 2026

- The key lights now follow the notes: a held key and a REC loop note light full, and the rain, wall bounces and
  mixtures light their note's key at a dimmer level while they sound. Before, one fixed key in each paint zone
  stayed lit for a blob's whole life, and the table that maps each key to its LED was never set up on this path,
  so in fact no key light showed at all.

## 5 · Elephant · November 30, 2026

- Twelve effects on the top row, two on each button: a tap for the first, another tap for the second, another for off.
  The second one's light blinks. The new ones are BUZZ, CAVE, UNDERWATER, MAGIC, ROBOT and RADIO.
- The effects change the friend's sound only. The beat plays on as it was, and night still darkens all of it.
- An effect stays on until it's tapped off or the FM-1 is switched off. SLEEPY doesn't wake up by itself any more.
- HICCUP, BUZZ and BACKWARDS follow the friend's notes and stop a moment after it goes quiet. FREEZE still holds what
  it caught.
- The Disco Moth is now the Queen Butterfly, with a crown and a magic wand, at a young fan's request. Same sound, and
  her sparkles, crown and wand glint.

## 4.1 · Disco Moth · November 29, 2026

- Stretch has a new look: a jack-in-the-box on a spring, in a jester's hat with a bell on each point. Same swoopy sound,
  and it still springs up for the high notes and squashes into its box for the low ones.
- In seven languages its name was "long neck". Now it's FEDERMANN, FJEDER, SPRETTEN, STUDSEN, RESSORT, MOLLA and
  VEERTJE.

## 4 · Disco Moth · November 29, 2026

- The dance squad: Wobble, the Disco Moth, Boombox, Pom-Pom and Stretch, five new friends with their own sounds and
  moves. That makes 100 friends.
- Friends blink, and they open their mouths when they sing. The Butterfly, the Disco Moth and the Bat flap their wings,
  the Bee, the Firefly and the Ghost hover, and the Firefly's light glows.
- A low-battery sign at the band's top right, only when the battery is low. A long name moves over to make room for it.
- Hold HOME and the band shows this release: its friend, its number and its name.
- A new one-minute video on the front page, starting with the dance squad's arrival from a short film.

## 3 · Cupcake · November 17, 2026

- FM-1s sold from autumn 2026 have a new flash chip (UC25HQ80). Rainbow mode now knows it, so they can save and be
  updated, and the installer walks a stuck one through a rescue.
- A Peacock, with a shimmer that runs across its tail (u/Quaglek's daughter's idea).
- Ten more songs to learn in FOLLOW, 34 in all, each with a friend's picture so a child who can't read yet knows which
  song it is (u/jrej). SEQ lights up where it picks the song.
- KEY, for grown-ups: hold HOME, then turn SELECT to move the whole toy up or down, like a capo.
- CHORDS plays every chord in full on every friend (@eyeball226 on YouTube).
- The front page counts installs and plays.

## 2 · Bunny · November 5, 2026

- Rainbow mode in ten more languages, each its own firmware: Portuguese (u/Competitive_Tank_150), Spanish, French,
  Italian, German, Dutch, Swedish, Norwegian, Danish and Japanese.
- Note names as DO RE MI, for the grown-ups to switch on (u/Competitive_Tank_150).
- Hats that fit every friend's head.
- 3 FRIENDS plays a major chord on every key.
- Seven more songs to learn in FOLLOW, and a card that says how each ALGORITHM setting plays.
- A switch for the staff, and KNOB 3 and KNOB 4 (ECHO and WIGGLE) work again.
- Every control on one page of the website, and a check in the installer before it writes anything.

## 1 · Axolotl · October 21, 2026

- 18 more friends, in sets: 94 in all.
- Ten hats, and three friends that play real recordings.
- COPY ME, a memory game: the friend plays a pattern and the child plays it back.
- Stars for every game won, and secrets at 10, 25 and 50 stars: a hat, the northern lights and a secret friend.
- Seven more beats, and a break beat played from Felucca's own drum loop.
- WRITE loops, with a new friend on each layer.
- Nine more songs to learn in FOLLOW, four more skies, a cheer when something is won, and a warmer sound for small
  speakers and children's headphones.
