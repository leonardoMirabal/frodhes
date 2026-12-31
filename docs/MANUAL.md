# Frodhes: user manual

**A physically modelled electric piano, vibraphone and marimba for the M-VAVE FM-1, the Ableton Move, the Akai MPC
and your computer.**

Frodhes is free firmware that turns the M-VAVE FM-1 into an electric piano, a vibraphone and a marimba. Every note
is computed live from the physics of the instrument: no recordings are played back. Around the instrument is a stage
effects chain (compressor, EQ, drive, filter, tremolo or wah, phaser, chorus, delay, reverb), and for playing there
are chords, an arpeggiator, a pattern recorder, scales and tap tempo.

On the electric piano, the hammer strikes a tine, the tine rings against its tonebar, and a magnetic pickup turns the
motion into sound. As on a real instrument, no two keys are quite the same: each one rings a little longer or
shorter and a little louder or softer than its neighbours, and every key stays exactly in tune. A held note from E2
to C6 has the tine's slow whirl: its level wobbles gently, about 2 dB, once or twice a second. In the bass the long
tine swings wide through the pickup's field, so on every tine type (STAGE 77, SUITCASE, EARLY FELT, BELL DYNO) the
low notes are deep and full, with the warm second and third harmonics of the real instrument, and a held bass note
sustains as a bass does. The same richness carries up smoothly through the middle of the keyboard to about D6, one
even tone across C3. Struck hard, the bass goes a touch sharp and settles as it rings. The vibraphone and the marimba are computed the same way (section 5).

Frodhes is an independent open-source project, not affiliated with or endorsed by M-VAVE,
the Rhodes or Fender trademark owners or any instrument maker. It comes with no warranty: install it at your own risk. The original
firmware can always be put back ([how](#going-back-to-the-original-firmware)). See [LICENSING.md](../LICENSING.md).

![The FRODHES page: TYPE (here BELL DYNO), TONE and BELL](manual/img/piano.png?v=d6338298)

## Contents

1. [Getting started](#1-getting-started): [install](#install), [your first sound](#your-first-sound),
   [pages and knobs](#pages-and-knobs), [presets](#presets), [saving a sound](#saving-a-sound),
   [how do I ...](#how-do-i-), [updating](#updating), [going back to the original firmware](#going-back-to-the-original-firmware)
2. [The idea: one page, four knobs](#2-the-idea-one-page-four-knobs)
3. [Buttons and knobs](#3-buttons-and-knobs)
4. [The pages](#4-the-pages)
5. [VIBES and MARIMBA: the bar instruments](#5-vibes-and-marimba-the-bar-instruments) (VIBES: [the vibraphone](#vibes-the-vibraphone), the motor [on and off](#the-motor-on-and-off); [MARIMBA](#marimba))
6. [Presets](#6-presets)
7. [Effects on and off](#7-effects-on-and-off)
8. [Tempo and sync](#8-tempo-and-sync)
9. [Scales](#9-scales)
10. [Sustain and polyphony](#10-sustain-and-polyphony)
11. [Sound and volume tips](#11-sound-and-volume-tips)
12. [MIDI](#12-midi)
13. [If something goes wrong](#13-if-something-goes-wrong)
14. [Specifications](#14-specifications)
15. [Appendix: the SMK-37](#15-appendix-the-smk-37)
16. [Appendix: the Ableton Move](#16-appendix-the-ableton-move)
17. [Appendix: the desktop plugin](#17-appendix-the-desktop-plugin)
18. [Appendix: the Akai MPC](#18-appendix-the-akai-mpc)

## 1. Getting started

### Install

You need the FM-1, a USB cable and a computer with Chrome or Edge.

1. Connect the FM-1 to the computer with USB.
2. Open [the emulator page](https://leonardomirabal.github.io/frodhes/#install) and go to **Install on your FM-1 or
   SMK-37**.
3. Press **Find my FM-1 or SMK-37**. When the browser asks, allow MIDI with SysEx.
4. Press the install button that appears. The page fetches the latest release's package for your model, shows its
   version and sha256, and checks both before it writes anything.
5. Keep the FM-1 connected until the page says **Done**. The FM-1 restarts into Frodhes. If it does not, switch it
   off and on.

While it installs, the FM-1 shows **WRITING** and a bar with the percent. Do not switch it off. If an install is cut
off (the cable pulled, the computer asleep), the FM-1 shows **UPDATE MODE** or **UPDATE FAILED** at every power-on
until you install again: connect it and open the page, which offers **Resume the install**.

Safari and Firefox cannot install, because they cannot send SysEx. Use Chrome or Edge, or the terminal installer
(see [Updating](#updating)). An SMK-37: see [SMK37.md](SMK37.md).

**Both cores.** Frodhes uses both of the FM-1's processor cores: the voices run on one and the effects on the
other. That gives 14 voices on every instrument, the reverb types at the full sample rate (as on the Move), and a
quick answer to a note: about 6.5 ms from a MIDI note to the headphone jack. `frodhes.fwsc` is the FM-1's only
package. (0.9.10 and 0.9.11 also had a one-core package with 10 voices; installing `frodhes.fwsc` replaces it, and
your settings, presets and pattern stay.)

**On a computer.** The same engine runs as a plugin in music software (CLAP, VST3, Audio Unit) on macOS, Windows and
Linux: [PLUGIN.md](PLUGIN.md#packages).

### Your first sound

<img src="manual/img/splash.png?v=23c51997" alt="The start screen: FRODHES, ELECTRIC PIANO + VIBES + MARIMBA" width="240" align="right">

Frodhes starts with its own screen: the name, its three instruments and the version installed. After a moment, or
as soon as you touch a button or a knob, it opens the **PERFORM** page. Play the keys: the first time, you hear
**F01 STAGE 77**, a stage electric piano.

- **MASTER** sets the volume of the headphone jack and of the USB audio.
- **REC** is the sustain pedal: hold it, or tap it to latch the sustain and tap again to release.
- **OCT−** and **OCT+** shift the keys by an octave, up to two. Hold one and press the other for octave 0.
- Connected to a computer, the FM-1 is also a USB audio input and a USB-MIDI keyboard.
<br clear="right">

### Pages and knobs

The screen shows one page with four cards. **K1-K4** always change the four cards you see, from top to bottom.

- Turn **SELECT** to go to the next or previous page. The page name is at top left, its place in the order at top
  right.
- Turn a knob quickly to move in bigger steps; turn it slowly for fine steps.
- The buttons jump to pages: **HOME** to PERFORM (press again for the FRODHES page), **EDIT** to CHORD, **ENV** to
  PHASER, **LFO** to TREM/WAH, **SEL** to DELAY, **ARP** to ARPEGGIO, **SEQ** to SEQUENCER, **GLO** to TEMPO and
  the setup pages. On its own page, the button switches that effect or tool on and off.
- **ALGORITHM** changes the instrument (TYPE) from any page: five electric pianos (the last is WHURLI), VIBES and MARIMBA. It scrolls STAGE 77, SUITCASE, EARLY FELT, BELL DYNO, WHURLI, VIBES, MARIMBA.
- **FX** switches all effects but the compressor off and on, to compare with the dry instrument.

On PERFORM the four knobs are DRIVE, FILTER, DELAY and REVERB. Turning one up switches that effect on. You can put
other controls on these knobs on the ASSIGN page.

### Presets

Turn **PRESETS** to browse. **F01-F23** are the factory sounds; **U01-U16** are your own. A preset loads when you
stop turning.

Loaded one by mistake? Hold **SAVE** for a moment to go back to the sound you had. Hold it again to return.

### Saving a sound

Changes you make are not kept when you switch off. To keep a sound, save it to a user preset:

1. Press **SAVE**.
2. Turn **PRESETS** or **K1** to choose a slot, U01-U16.
3. Press **SAVE** again. Press **HOME** to cancel.

A preset you had just turned to when you pressed SAVE the first time does not load afterwards: the sound you
saved (or, after HOME, the sound you had) keeps playing.

The bottom line shows **SAVING...** until the sound has died away, then **SAVED**. Settings such as the MIDI
channel, the tempo and the display are kept by themselves: let the FM-1 rest silent for two seconds before you
switch it off.

### How do I ...

- Play softer or harder: KEY VEL and TOUCH for the FM-1's keys, RESPONSE for the sound ([the velocity page](#voice-33-velocity)).
- Change the instrument's character: the [VOICE pages](#voice-13-and-23), right after the FRODHES page.
- Shape the tone: the [EQ](#eq) page. Add grit: the [DRIVE](#drive) page.
- Make a pattern vary from pass to pass: CHANCE on the [SEQUENCER 2](#sequencer-2) page.
- Sync to a computer or a drum machine: MIDI clock, [section 8](#8-tempo-and-sync).
- Record into a computer: choose **Frodhes FM-1** as the audio input in your recording software.
- Use a sustain pedal: send CC 64 over MIDI ([section 10](#10-sustain-and-polyphony)).
- Get back to the dry sound: **FX** ([section 7](#7-effects-on-and-off)).
- Fix a problem: [section 13](#13-if-something-goes-wrong).

### Updating

Install a new version the same way as the first one. Your settings, your user presets and the sequencer's pattern
are kept. The factory presets can change from one version to the next; a user preset you saved keeps its own sound.

From a terminal, with the installer in this repository (it needs `pip install mido python-rtmidi`):

```sh
python3 tools/fm1_install.py frodhes.fwsc
```

Download [`frodhes.fwsc`](https://github.com/leonardoMirabal/frodhes/releases/latest/download/frodhes.fwsc) first:
that link always gives the latest release. Use the installer as it is in this repository now: an old copy may not
find an FM-1 that runs Frodhes.

### Going back to the original firmware

Use the "Official firmware" section of [thefirmwarehub.com](https://thefirmwarehub.com) with the V15 file from
m-vave.com. If the original firmware behaves oddly afterwards, use its own System > Reset Patches.

## 2. The idea: one page, four knobs

The screen shows **one page at a time**, with **four cards**, one per knob, drawn as rows from K1 at the top to K4
at the bottom: **K1–K4 always turn the four cards you see**. Under the top line, the page's name is on the left in
amber and its place in the SELECT order on the right (3/27). Turn **SELECT** to move between pages, or press a
page's button to jump straight there. The pages, in SELECT order:

PERFORM · FRODHES (main) · VOICE 1/3 · VOICE 2/3 · VOICE 3/3 · COMPRESSOR · EQ · DRIVE · FILTER · TREM/WAH · PHASER · CHORUS ·
DELAY · REVERB · REVERB 2 · TEMPO · SCALE · CHORD · ARPEGGIO · LFO · SEQUENCER · SEQUENCER 2 · ASSIGN · SETUP · MIDI ·
DISPLAY · DISPLAY 2

**The VOICE pages belong to the instrument.** Each TYPE brings its own controls, four to a page: the electric piano
types (WHURLI too) have two (VOICE 1/3: TONE, BARK, BELL, HAMMER; VOICE 2/3: DECAY, RELEASE, NOISE, TUNE), VIBES three
(VOICE 1/4: STRIKE, MALLET, TUBE, WEIGHT; 2/4: RING, DAMPER, NOISE, TUNE; 3/4: the motor), MARIMBA two (VOICE 1/3:
STRIKE, MALLET, TUBE, WEIGHT; 2/3: RING, MUTE, NOISE, TUNE). The last VOICE page is the same on every TYPE: the
[velocity page](#voice-33-velocity) (RESPONSE, TOUCH, KEY VEL). SELECT walks them in order; changing the TYPE
changes the pages with it.

**Reading a card.** Each card shows its knob (K1–K4, small), the control's name, and its value on the right in large
figures, every value the same size and ending at the same place. Most values have their unit beside them in small
letters (Hz, kHz, ms, s, dB, c for cents, %); the EQ's cards show the number only. What is drawn behind the value tells you at a glance what kind of control it is:

- **An amount** (DEPTH, MIX, a time, a frequency ...): the card is a fader. It fills with warm amber from the left up
  to the value, with a bright amber edge where the fill ends (the edge stops short of the letters, so it never cuts a
  number): empty at 0, full at the top.
- **A MIX** (DELAY MIX, DRIVE MIX, REVERB MIX): a fader in two colours, split by a thin grey line at the middle (64).
  Up to the line it fills in the accent colour (the dry sound whole, the effect coming in); past it, in the accent's
  opposite colour (the effect whole, the dry going out). The card reads **DRY** at 0, **50/50** at 64 and **WET** at
  127, and shows the bar alone in between.
- **A selector** (TYPE, EFFECT DIG / ANA / TAPE, a filter type, a note value, a scale, a chord type ...): the card is cut
  into one block per option, and the blocks light up to the option it is on, each with a small cap at its foot (amber
  lit, grey not); the option is written out in full (**STAGE 77**, **LP18**, **1/16**). An option called OFF lights no
  block. With more than 16 options (MIDI CHANNEL, ASSIGN) only the caps are drawn, as a ruler. A rate or a time synced
  to the tempo is a selector too: its note value.
- **A switch** (ON / OFF: an effect on its page, the motor, TRS IN): a round light before the word, amber when ON, an
  empty ring when OFF.
- **A knob with named spots** (the bar instruments' STRIKE: CENTRE, L/3, EDGE; MALLET on VIBES: SOFT, YARN, CORD,
  RUBBER, on MARIMBA: SOFT, MED, HARD, RUBBER): a fader, with the name when the knob is on one, else the number
  between two of them.

A few names too long for their card are written shorter, in the same large letters: on ASSIGN **TRM/WAH**, **TRM
RATE**, **TRM SHP**, **PHA SPD**, **PHA FDBK**, **CHO SPD**, **DLY FDBK**, **CMP GAIN** (the compressor's make-up).

**The card you are turning** gets a thin amber frame and its name turns amber (white where it sits on the fill), for about a second after you stop.
The numbers are rounded to what fits on the card (1.486 s shows 1.5 s, +11.8 dB shows +12 dB).

The top line shows the preset, the octave (O+1, O−2...), **SUS** while the sustain is held, **BYP** while the effects
are bypassed, the tempo and, last, the battery. The battery has three segments (the last one left turns the accent colour,
an empty outline means charge it soon); while USB powers the FM-1 it shows a bolt instead. It follows the battery
slowly (over about ten seconds), so it does not flicker. The bottom line explains the page's button or shows a live reading; when you change a
preset or switch an effect it briefly shows what happened, in large letters.

## 3. Buttons and knobs

| Control | What it does |
| --- | --- |
| **SELECT** (knob) | Next / previous page |
| **K1 K2 K3 K4** | The four cards on the current page |
| **ALGORITHM** (knob) | The TYPE (the five electric pianos, VIBES and MARIMBA), from any page (on SEQUENCER: the step cursor) |
| **PRESETS** (knob) | Browse the sounds F01–F23 and your U01–U16 (loads when you stop turning; on SEQUENCER: bar by bar) |
| **MASTER** (knob) | Volume (it glides as you turn it, without steps) |
| **HOME** | PERFORM page; press again for the main page (titled FRODHES), and back |
| **EDIT** | CHORD page; press again there to switch chord mode on / off (it comes back with the last chord type) |
| **ENV** | PHASER page; press again there to switch the phaser on / off |
| **LFO** | TREM/WAH page; press again there to switch it on / off |
| **SEQ** | SEQUENCER page; there it switches recording on / off, held 1 s it clears the pattern |
| **SEL** | DELAY page; press again there to switch the delay on / off. On ARPEGGIO, and on every page while the arpeggiator is on: the arpeggiator's HOLD on / off |
| **ARP** | ARPEGGIO page; press again there to switch the arpeggiator on / off |
| **GLO** | TEMPO page; press again for SETUP, again for MIDI, again for DISPLAY, and back to TEMPO |
| **FX** | All effects but the compressor off / on at once (see [7](#7-effects-on-and-off)) |
| **PLAY** | Tap tempo, on every page (ARPEGGIO too); on SEQUENCER, start / stop the loop, except while the arpeggiator is on: then it taps the tempo there too |
| **REC** | Sustain pedal |
| **SAVE** | Save the sound to a user preset; hold to undo the last preset load |
| **OCT− / OCT+** | Octave down / up (±2); hold one and press the other: back to octave 0; hold both for a second: [a USB keyboard](#a-keyboard-on-the-usb-port-usb-host) on the USB port, or back to the computer (as SETUP's USB HOST; the octave stays) |

**Fast turns.** Turn K1-K4 quickly and the value moves in bigger steps, so one quick turn covers the whole range:
2 steps a click when the clicks come less than 40 ms apart, 4 under 20 ms, 8 under 10 ms. Turn slowly for single
steps; a turn after a rest always starts with single steps. This works on amounts (DEPTH, MIX, FREQ ...), BPM and
TUNE. Choices, note values and short ranges (under 32 steps) always move one step a click. SELECT, ALGORITHM,
PRESETS and MASTER do not speed up.

The lights tell you what is on: LFO (tremolo / wah), ENV (phaser) and SEL (delay) light up when their effect is on
(on ARPEGGIO, and on every page while the arpeggiator is on, SEL shows HOLD), ARP while the arpeggiator runs, EDIT while chord mode is on, SEQ while the sequencer
plays (blinking while it records), FX when the effects are
active, REC while the sustain holds (from MIDI CC 64 too), PLAY on the beat when something is synced (and while the
sequencer or the arpeggiator plays; PLAY LED on the DISPLAY page switches it off), HOME on PERFORM and the main page,
GLO on TEMPO, SETUP, MIDI, DISPLAY and DISPLAY 2,
OCT− / OCT+ while the octave is shifted, SAVE blinking in save mode, and each key while it is held, or its note is
held over MIDI (USB or TRS), or the sustain holds it and it still rings (a note let go before the pedal went down
stays dark; see LEDS on the DISPLAY page, and SUSTAIN LEDS on DISPLAY 2).

## 4. The pages

### PERFORM

![PERFORM](manual/img/perform.png?v=f156e86f)

The first page, made for playing: four knobs for the sound while you play. Out of the box they follow the effects
chain from left to right: the drive, the filter's cutoff, and the dry / wet of the delay and the reverb:

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **DRIVE** | How much overdrive (the DRIVE page's AMOUNT) |
| K2 | **FILTER** | The filter's cutoff, from fully open (16 kHz: no filter heard) down (turning it down with the filter off switches it on as LP18) |
| K3 | **DELAY** | How much delay |
| K4 | **REVERB** | How much reverb |

The tremolo / wah, phaser and chorus have their own buttons and pages, and any of them can be put on a knob on
**ASSIGN**.

Turning an effect up from here **switches it on**, so you can go from dry to wet with one knob; its light comes on.
Turning it back to 0 makes it dry again (the effect stays switched on; its button switches it off). **FX** still bypasses all of them at once.

### FRODHES (the main page)

The page after PERFORM (press **HOME** twice) carries the instrument's name as its title and holds the essentials.

![The main page](manual/img/piano.png?v=d6338298)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **TYPE** | The instrument: **STAGE 77** (the classic stage piano), **SUITCASE** (clean and round, with no bark, through its own amp and four 12-inch speakers in a closed cabinet: warm lows, a rolled-off treble), **EARLY FELT** (early felt hammers: rounder, darker), **BELL DYNO** (a modified, bell-like voicing: glassy), **WHURLI**, a reed piano with a growl (see [WHURLI](#whurli-the-reed-piano)), **VIBES**, the vibraphone (see [VIBES](#vibes-the-vibraphone)), or **MARIMBA** (see [MARIMBA](#marimba)). Applies to the next notes. |
| K2 | **TONE** | Where the tine sits against the pickup: lower is rounder and warmer, higher is more bell and midrange (the same as VOICE 1/3's TONE). On VIBES and MARIMBA: **MALLET** |
| K3 | **BELL** | The bright metallic overtone at the start of each note (the same as VOICE 1/3's BELL). On VIBES: **MOTOR** on / off; on MARIMBA: **TUBE** |

### VOICE 1/3 and 2/3

The instrument's own pages: on an electric piano type there are two, right after the main page, then the
[velocity page](#voice-33-velocity) (VOICE 3/3). On **VIBES** there are three, with the vibraphone's controls: see
[VIBES](#vibes-the-vibraphone). On **MARIMBA** there are two, with the marimba's controls: see [MARIMBA](#marimba).

![VOICE 1/3](manual/img/voice1.png?v=bfbe1360)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **TONE** | Where the tine sits against the pickup: lower is rounder and warmer, higher is more bell and midrange, brighter all the way to the top at the same loudness |
| K2 | **BARK** | How close the pickup is: more bark (the growl of hard notes) and more output. The hardest strikes (near velocity 127) stay clean: the growl levels off there instead of overdriving the pickup, and they are still louder and brighter than a firm note |
| K3 | **BELL** | The bright metallic overtone at the start of each note. Over 5.0 it adds more bell from C4 down, less toward C5 and none above, so the top keys stay clean; under 5.0 it takes the bell away on every key |
| K4 | **HAMMER** | Hammer hardness: softer is darker, harder is brighter |

![VOICE 2/3](manual/img/voice2.png?v=55550a06)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **DECAY** | How long a held note rings |
| K2 | **RELEASE** | How fast the damper stops a note when you let go |
| K3 | **NOISE** | The instrument's mechanical sounds: the damper's soft knock and the felt's sound when you let go, a soft thud when the sustain pedal (or REC's latch) goes down or up, and (on SUITCASE, EARLY FELT and BELL DYNO, not on STAGE 77) the hammer's thunk as a key is struck. The key-up and pedal sounds follow the note: quieter after a soft or a faded note, and up to NOISE 48 (the default) always under it, so letting go never makes the sound louder. Above 48 the key-up knock grows into a clear knock that is part of the note's ending at 127: still quieter than the note over its length, though its first moment can stand a few dB over the note's last; stronger after a loud or short note, softer after a soft or faded one; 0 is none |
| K4 | **TUNE** | Fine tuning, ±50 cents |

The VOICE settings (and TYPE, TUNE, SPREAD) apply from the next strike: a note that is already ringing keeps the
sound it was struck with. Strike that note again after a change and it starts over with the new settings, the old
sound fading out in 2.2 ms, as a note taken over does ([polyphony](#10-sustain-and-polyphony)); strike it again with
nothing changed and the new strike adds to the ringing note, as on the instrument. The same holds on VIBES and
MARIMBA.

### VOICE 3/3: velocity

The last VOICE page of every TYPE (VOICE 3/3 on the electric piano types and MARIMBA, VOICE 4/4 on VIBES) holds the
velocity settings. They work in two separate layers:

- **TOUCH and KEY VEL** turn a press of the FM-1's own keys into a velocity. A MIDI note (USB or TRS) plays **even
  in loudness** instead: velocity 1 is the TYPE's softest note, 127 its loudest, and each step in between is the same
  step in loudness, on every TYPE. Another keyboard brings its own velocity curve, so TOUCH and KEY VEL leave MIDI
  notes alone.
- **RESPONSE** is how the electric piano sounds at each velocity, the same for every note: the keys, MIDI, the
  arpeggiator, the sequencer. It changes the sound only, never the velocity: the notes sent out over USB-MIDI, the
  sequencer's recording and the arpeggiator keep the velocity played. The notes sent out carry the press's strength
  (the MIDI velocity that plays the note back the same), so a recording played back into the FM-1 sounds as played.

![VOICE 3/3: RESPONSE, TOUCH, KEY VEL](manual/img/voice3.png?v=2c3f1cf3)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **RESPONSE** | How the instrument answers velocity, for every note (taken at each new note, so a change never jumps a ringing one). **FULL** (the default): the full dynamic range, soft notes very soft (about 32 dB from velocity 20 to 127), and the level rises slowly through the middle velocities and steeply toward the top, as a struck instrument does (velocity 64 about 19 dB under 127, 88 about 13 dB). **LIGHT**: a light touch, soft and medium notes come out louder (about 25.5 dB from 20 to 127, as 0.9.9), so even playing is easier. The tone is the same in both at every key and velocity: only the level differs, and the hardest notes play at the same loudness in both. On VIBES and MARIMBA, FULL is their own response and LIGHT lifts the soft notes smoothly, less the harder you play (about 8 dB at the softest, nothing at 127, the same tone), so every harder note is still louder. Not part of a preset (CC 40) |
| K2 | **TOUCH** | How the FM-1's keys turn a press into a velocity. **MEDIUM** (the default): a medium press plays KEY VEL, a harder one louder, a softer one quieter. **LIGHT**: the same press plays louder, for a light hand. **HEAVY**: you have to press harder for the same velocity. **FIXED**: every press plays KEY VEL, however hard (no key velocity) |
| K3 | **KEY VEL** | How hard the FM-1's own keys strike: the velocity of a medium press (harder presses play louder, softer ones quieter), and with TOUCH at **FIXED** the velocity of every press. Around 60–80 soft and round, 96 medium (the default). With velocity on, a medium press plays at most 107, so a harder press always has room to play louder: KEY VEL from 108 to 127 lifts the soft presses instead (at 127 the lightest press plays 21). With TOUCH at FIXED, 108–127 is hard with bark. MIDI notes are not changed by KEY VEL (they play even in loudness) |

The same page on VIBES (VOICE 4/4, after the motor) and on MARIMBA (VOICE 3/3):

![VOICE 4/4 on VIBES: the velocity page](manual/img/voice4-vibes.png?v=b887dd82)
![VOICE 3/3 on MARIMBA: the velocity page](manual/img/voice3-marimba.png?v=0ccb1d48)

**Which keys sense velocity.** The keys are rubber domes; the FM-1 reads how firmly each one lands. The 20 keys **F3
to C5** do this. The top 7 keys (**C#5 to G5**) have no way to measure it: they play the average of your recent
presses, so they follow how you are playing (after 5 s without a press, KEY VEL again). A note starts a few
milliseconds after the key closes, while the reading comes in. The notes the keys send over USB-MIDI carry the same
velocity. Each key learns how firmly you can press it: a press as firm as your firmest so far plays a little under 127 (119 at KEY VEL 96, 122 from KEY VEL 107 up), and only a clearly firmer one reaches 127, so velocity 127 stays for the hardest hits. TOUCH and KEY VEL belong to the FM-1, not to a preset (a preset does not change them). The browser
emulator has no velocity: its keys play at KEY VEL.

### WHURLI: the reed piano

Turn **ALGORITHM** (or the TYPE card) to **WHURLI** and the FM-1 plays a reed electric piano. Where the other electric
pianos strike a tine, each WHURLI key plucks a flat steel reed, and a pickup beside it turns the reed's motion into the
sound: a thin, reedy, slightly hollow note when you play softly, and a throaty growl, a bark, when you strike hard. It
is built from physics (the reed's own modes, the felt hammer, the pickup and the small amp and speaker around it) and
plays no samples.

![The main page on WHURLI](manual/img/piano-whurli.png?v=0cf3f438)

![VOICE 1/3 on WHURLI: TONE, BARK, BELL and HAMMER](manual/img/voice1-whurli.png?v=846c210e)

WHURLI uses the electric piano's own pages, so what you know carries over: VOICE 1/3 (TONE, BARK, BELL, HAMMER),
VOICE 2/3 (DECAY, RELEASE, NOISE, TUNE) and the [velocity page](#voice-33-velocity). Its keys run from A1 to C7: a note
outside that range plays nothing. Pitch bend works as on the other electric pianos.

**How the growl works:**

- **BARK** is how much growl there is: how far the reed swings into the pickup when you strike hard. At 0 the note
  stays clean at every velocity; the higher it goes, the earlier in the velocity range the growl starts and the more of
  it there is. Soft notes stay sweet at any setting, and the hardest strikes level off instead of overdriving.
- **HAMMER** is the hardness of the felt: a harder hammer reaches the growl at a lower velocity and makes it brighter
  and sharper; a softer one is rounder and takes more effort to growl.
- **RESPONSE** (VOICE 3/3) sets how hard you have to play. **FULL** saves the growl for the top of the range and keeps
  soft notes very soft; **LIGHT** lifts soft and medium notes, so the growl comes in with a lighter hand. The tone is
  the same in both: only the level differs.

BARK sets how much, HAMMER where it starts and how sharp it is, RESPONSE how hard you have to play. For a sweet, nearly
clean reed piano take BARK down and HAMMER softer; for a growl on every chord, BARK up, HAMMER harder, RESPONSE LIGHT.

**Presets:** **F20 WHURLI** (dry), **F21 REED GROWL** (bark and a hard hammer), **F22 REED TREM** (the tremolo
piano) and **F23 REED SOFT** (soft and mellow). Over MIDI, a Program Change (35 to 38) loads them, and the TYPE
controller selects WHURLI at CC 80 values 103 to 127.

### COMPRESSOR

![COMPRESSOR](manual/img/comp.png?v=e4fd5044)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **THRESH** | **OFF** at 0: turn it up to switch the compressor on; then where it starts, down to −40 dB. Lower = more compression |
| K2 | **RATIO** | How strongly it compresses: 1.5:1 to 20:1 |
| K3 | **ATTACK** | How fast it grabs a note: low (0.1 ms) catches the hammer's attack, high (50 ms) lets it through |
| K4 | **MAKEUP** | A trim on top of the compressor's own make-up: 0 to +24 dB |

**THRESH** is its on / off: turn it up from OFF and the compressor comes on at −16 dB (where the presets set it) with
MAKEUP at +1.9 dB (+5.3 dB on VIBES and MARIMBA), which keeps the volume of what you play about the same (a quiet, dying tail comes up, as under
any compressor; back to OFF switches it off). Switching it on or off fades
over about 46 ms, so it never clicks. The bottom of the page is a gain-reduction meter, as on a hardware compressor: its segments light from 1 dB
to 30 dB of reduction (scale 3, 6, 10, 20, 30), a bright segment holds the peak for a second, and the number on the
right is the reduction now in dB. The compressor
comes first in the chain, right after the piano. It stays clean on chords: it holds its reduction across a note's
waveform and lets it go smoothly (about 0.1 s), so it adds no roughness of its own; after a loud chord a soft note
comes back to full level within about 0.3 s.

Below −17.6 dB THRESH brings its own make-up: it gives back the first few dB of reduction, so moderate playing
keeps its level while the loudest parts are squeezed. It never gives back more than the compressor is taking at that
moment, so no peak comes out louder than with the compressor off (MAKEUP, set by hand, can still raise it). Past −25 dB a strike gets the full RATIO and a held
note then relaxes to about two thirds of the reduction over 0.2 s, so heavy settings bring the sustain up instead of
clamping it. Its release follows the music: a chord's beating does not pump it, a new strike lets it go at RELEASE's
speed. It grabs at ATTACK's speed only when a note is struck; between strikes it follows a rising level gently, as it
lets go, so the slow beating of a low chord does not move its gain either and low chords stay clean.

### EQ

![EQ](manual/img/eq.png?v=080fc740)

A three-band equaliser between the compressor and the drive, so it shapes what the drive hears: more bass into the
drive makes it break up thicker, less makes it tighter; a mid boost makes it sing. With the drive off it is simply an
EQ on the piano.

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **LOW** | A low shelf at 120 Hz: −15 to +15 dB |
| K2 | **MID** | A bell (Q 0.9) at MID FREQ: −15 to +15 dB |
| K3 | **MID FREQ** | Where MID acts: 200 Hz to 5.0 kHz (1.0 kHz in the middle) |
| K4 | **HIGH** | A high shelf at 5 kHz: −15 to +15 dB |

Each gain moves in steps of about 0.24 dB. The middle of each knob (+0.0) is flat; with LOW, MID and HIGH all at
+0.0 the EQ leaves the sound untouched. The cards show the gains in dB and MID FREQ in Hz (1.0K = 1.0 kHz), without
the unit. Every knob glides, so turning one while you play never steps or clicks. The EQ is part of the sound and is
saved in presets; the factory presets have it flat, and so do presets saved before the EQ was there. Over MIDI: CC 34
LOW, 35 MID, 36 MID FREQ, 37 HIGH (64 = +0.0 dB).

### DRIVE

![DRIVE](manual/img/drive.png?v=3ff0b9f8)

The amp drive, right after the compressor and the EQ (before the filter). AMOUNT can also be put on a PERFORM knob (DRIVE on ASSIGN). There are five drives, all
overdrive types (none of them a fuzz): **FDRV** is the original Frodhes drive, and the other
four each follow a classic overdrive circuit type faithfully (its filters, its clipping and its tone stage, computed
live like the instruments, never sampled).

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **EFFECT** | The drive's type, or **OFF**: **FDRV**, **KHLON**, **TSH8**, **OHCD** or **BHLUE** (below). Switching it on with AMOUNT at 0 gives it a starting amount. A new type takes over smoothly: the one playing fades out, then the new one fades in (about a tenth of a second); only one type plays at a time |
| K2 | **AMOUNT** | How hard the piano drives the type, from clean to its fullest (what each type does on the way is below); at 0 there is no drive |
| K3 | **TONE** | The type's own tone control (below). On FDRV the middle leaves the sound as it is; on the other four TONE is the circuit's own tone knob, so its middle is that circuit's usual voice, not always flat |
| K4 | **MIX** | Dry / driven, the same on every type and on every effect's MIX: from 0 (**DRY**, clean) to the middle the clean piano stays whole and the drive comes in; at the middle (**50/50**) both are whole; from there to the top (**WET**, the default) the drive stays whole and the clean piano goes out |

The types:

| Type | The sound | AMOUNT | TONE |
| --- | --- | --- | --- |
| **FDRV** | The original Frodhes drive: a warm amp-like overdrive. Its clipping runs at twice the sample rate, so hard-driven high notes bring very little of the folded, out-of-tune tones a plain clipper makes | Low settings warm the sound a little, above the middle a single note starts to break up, the top is a full, compressed overdrive. It changes the tone, not the volume (big chords come out a little lower at the top, as an amp squashes them) | Darker (down to the highs gone) or brighter (up to +6 dB of treble); the middle (+0.0) leaves it as it is |
| **KHLON** | A clean-blend overdrive: clean paths run beside the clipped one (soft germanium-style diodes), so the notes keep their body and the low end stays mostly clean until AMOUNT is high | Low: a clean boost, the sound a little thicker, hardly any grit; the middle: a light edge on the attacks; the top: a full overdrive, the bass breaking up too. Turning AMOUNT onto its last step (10.0), or back off it, passes briefly through the clean sound, without a click | An active treble control from about 400 Hz up: a cut at the bottom, a little lift at the middle, a strong treble boost at the top. With AMOUNT and TONE both near the top the high notes turn bright and edgy; its clipper is anti-aliased, so they bring very little fizz of folded tones |
| **TSH8** | A mid-hump overdrive: the clean sound plus a clipped, mid-focused copy (soft, symmetric clipping). The bass is driven less than the mids, so chords stay clear and single notes sing. Set for a soft input, so it stays smooth | Low: a light edge in the mids; the middle: a warm crunch; the top: a singing, compressed overdrive | Dark through most of its travel; the highs open in the last quarter. It never lifts the treble above flat |
| **OHCD** | A MOSFET overdrive: a firmer edge (a sharper clipping knee) and a mid-focused sound. AMOUNT covers the circuit's own drive knob over its whole range | Low: nearly clean with a little bite; the middle: a crunchy but still open overdrive; the top: a thick, saturated drive | A treble cut: darker counter-clockwise, brightest at the top |
| **BHLUE** | A two-stage soft overdrive, transparent and amp-like: soft diodes that never clip hard, the low end driven much less than the mids | Low: almost clean, a little warmer; the middle: a light crunch; the top: a thick, round overdrive | A treble cut: at 0 the highs are gone above about 400 Hz, the middle rolls off from about 500 Hz, the top is the brightest (open to about 2 kHz) |

**TONE and the compressor.** The compressor sits before the drive, and every factory preset has it on. On loud
chords it holds the level that reaches the drive, so there TONE's lower half (from 0 to the middle) changes the
treble less than its upper half: on a loud chord at AMOUNT 110 about 2.6 dB at 8 kHz for the lower half and 3.5 dB
for the upper (0.9.9: 5.7 and 4.2 dB, with a compressor that let a little more level through). With the compressor
off (COMPRESSOR THRESH at OFF) TONE has its full range: about 9.5 dB for the lower half and 4.5 dB for the upper.

Each type is set to about the loudness of the drive switched off on played phrases (chords, a bass line, a melody), so
switching types, or switching the drive on, changes the character of the sound, not its volume. Like any overdrive
they also even the level out: a long note's attack is held down and its fading tail held up, so a held chord's tail
rings a few dB louder than with the drive off. The four circuit types lean to the middle: a single note in the middle
of the keyboard comes out louder than with the drive off (about 4–9 dB at AMOUNT 80); KHLON, TSH8 and OHCD also make
the lowest notes softer (C2 about 3–6 dB).

When the drive is off, a DRIVE knob on PERFORM shows **OFF**; turning it up there switches
the drive on with the type you used last (after the FM-1 is switched off and on: the preset's type, or FDRV if the
drive is off in it). The type is part of the sound and is saved in presets. Moving any of the
knobs glides, so you can turn them while you play. Over MIDI: CC 81 AMOUNT, 82 TONE, 83 MIX, 84 the type:
0–63 OFF, 64–75 KHLON, 76–87 TSH8, 88–99 OHCD, 100–111 BHLUE, 112–127 FDRV.

**In the desktop plugin** the first type is **WARM** in place of FDRV: a warm, smooth overdrive of the plugin's own,
with the same knobs, the same CC 84 band and the same place in the presets (a preset with FDRV plays WARM there). The
other four types are the same. The FM-1, the Move and the MPC keep FDRV.

### FILTER

![FILTER](manual/img/filter.png?v=ff9471b8)

A resonant filter right after the drive (before the tremolo and the other effects), moved by its own LFO. It
filters the driven sound: a low-pass after the drive smooths its edge, a resonant sweep stays clean of the drive's
clipping.

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **TYPE** | **OFF**; **LP12** / **LP18** low-pass (12 or 18 dB per octave: the higher, the steeper); **HP12** / **HP18** high-pass; **BP** band-pass; **NOTCH**. The default is **LP18** fully open (16 kHz), so the filter is ready: turn FREQ (or PERFORM's K2) down and it closes |
| K2 | **FREQ** | The cutoff, 30 Hz to 16 kHz |
| K3 | **RESO** | Resonance: from smooth to a whistling peak at the cutoff |
| K4 | **LFO** | How far the LFO moves the cutoff (up to ±4 octaves); the LFO itself is set on the next page, FILTER LFO |

On PERFORM, K2 is the filter's cutoff by default. Fully open (LP12 or LP18 at 16 kHz, no resonance, no LFO) the
sound passes untouched, exactly as with the filter off; turning FREQ down glides into the filter, without a click.
On the low-pass types the input is turned down as the cutoff falls, so a resonant sweep stays near the level of the
unfiltered sound instead of jumping out on the resonant peak. The factory presets use the default; your own presets keep what you saved, and so does the
sound the FM-1 was left on. Over MIDI: CC 70 TYPE, 74 cutoff, 71 resonance, 72 LFO amount.

### FILTER LFO

![FILTER LFO](manual/img/lfo.png?v=ce8bee90)

The filter's LFO, the page right after FILTER (it moves FREQ by the FILTER page's LFO amount).

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **SHAPE** | **SINE**, **TRI**, **SAW** (rising), **RAMP** (falling), **SQR** (square), **S&H** (a random step each cycle) |
| K2 | **RATE** | Free, 0.01 Hz (one sweep every 100 seconds) to 12 Hz, in even musical steps (below 1 Hz in hundredths, "0.01"); when SYNC is set it shows and steps note values |
| K3 | **SYNC** | **FREE**, or locked to the tempo: 1/32 to 4 bars |
| K4 | **RETRIG** | **FREE** (it runs on its own) or **KEY** (it starts from the beginning with every note) |

The free RATE reaches 0.01 Hz from 0.9.17 on (before, 0.5 Hz was the slowest). A preset of your own or a recording
saved before then with the LFO free-running keeps its RATE position, so it now plays slower (the old slowest, 0.5 Hz, now
plays 0.01 Hz; 0.5 Hz is now CC 76 at 70; the top is unchanged); the factory presets sound as before.

### TREM/WAH

![TREM/WAH](manual/img/trem.png?v=5b4dcf26)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **EFFECT** | **OFF** (it remembers the effect that was on: LFO pressed twice, or turning DEPTH up on PERFORM, brings that one back), **PAN** (the suitcase piano's stereo vibrato: the sound moves between the sides at constant power), **TREM** (volume tremolo), **WAH** (touch wah: harder playing opens it; it keeps the sound's level at every DEPTH and RATE, so a closed wah on a high chord or a soft high note is not quieter and a low one not louder, and its level make-up keeps a note's attack within 2 dB of its dry peak; MARIMBA's top octave, whose notes are very short, still comes out a little quieter) |
| K2 | **DEPTH** | How deep |
| K3 | **RATE** | How fast; on WAH, the resonance (it glides as you turn it, without a click). When synced it shows a note value |
| K4 | **SHAPE** | Two halves. Up to the middle (0–64): from a smooth sine to a square, choppy pulse. Above it (65–127): an amp's tremolo, the square easing back into a sine: the level falls more slowly than it comes back (at the top the dip takes about two thirds of each cycle), it moves evenly in loudness so a deep setting breathes rather than chopping to silence (the deepest dip stays at −30 dB), and loud playing makes it a little shallower (up to a quarter less depth at full level). On PAN the upper half gives the same slower swing. On WAH the card shows **-**: SHAPE does nothing there and keeps its value for TREM and PAN |


On **VIBES** the vibraphone's motor is not here but on its last VOICE page, VOICE 3/4 (see [the motor: on and off](#the-motor-on-and-off)); TREM/WAH can run on top of it.
### PHASER

![PHASER](manual/img/phaser.png?v=368a605d)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **EFFECT** | Off / on |
| K2 | **DEPTH** | How far it sweeps. Below the middle the sweep also moves up as it narrows, to the top of its range at 0: a small DEPTH is a gentle movement in the treble, not a fixed notch in the middle of the sound |
| K3 | **SPEED** | How fast: 0.25–6 Hz (a note value when synced) |
| K4 | **FEEDBK** | Resonance: more pronounced, vocal sweeps (it never builds up on the bass) |

### CHORUS

![CHORUS](manual/img/chorus.png?v=08e52e45)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **EFFECT** | Off / on |
| K2 | **DEPTH** | Amount and width |
| K3 | **SPEED** | How fast: 0.25–6 Hz (a note value when synced) |
| K4 | **SYNC** | Free, or locked to the tempo as a note value |

Phaser and chorus are two separate effects and can run together (the phaser feeds the chorus). The phaser never
adds peak: a chord's loudest moments stay within 0.5 dB of the phaser switched off at every DEPTH, so the
deeper settings (DEPTH from about 48, where the notches cut most) sound 2-3 dB quieter on average rather than louder
on the peaks; its notches sweep through the sound, so a single note still dips and swells as they pass it; the bass is
not lifted and keeps the sound close to the middle
(its two sides 30° apart). The chorus makes the sound wider in stereo, which on headphones sounds bigger; its level is
set so that it does not also sound louder, and it leaves the bass (below about 200 Hz) as it is, so low notes keep
their weight.

### DELAY

![DELAY](manual/img/delay.png?v=dc291f09)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **EFFECT** | **OFF**, **DIG** (clean digital), **ANA** (darker, with a little wow and flutter), **TAPE** (a tape echo: one playback head, warm saturating repeats, playback-head EQ, wow and flutter) |
| K2 | **MIX** | Dry / echoes: from 0 (**DRY**, no echoes) to the middle the dry sound stays whole and the echoes come up; at the middle (**50/50**) the first echo is as loud as the dry sound; from there to the top the echoes stay whole and the dry sound goes out, so at 127 (**WET**) only the echoes play |
| K3 | **TIME** | Echo time, free in milliseconds; when DLY SYNC is set on TEMPO it shows and steps note values |
| K4 | **FEEDBK** | How many echoes, the same at any MIX. On ANA and TAPE the top of the knob (from about 115) lets the echoes build up on their own (below) |

**TAPE** works like a tape echo with one record and one playback head: TIME sets the tape's speed, so a longer
TIME is a slower tape with darker echoes, and turning TIME bends the echoes' pitch while the motor follows (one to two
seconds). Each repeat goes through the tape again: loud repeats compress and soften, the lows gain a small bump and
the highs fall off. TONE moves the high-frequency roll-off (70 = as the tape plays).

**FEEDBK** alone sets how many echoes, on every type and at any MIX (turning MIX changes how loud the echoes are, not
how many). On ANA and TAPE, up to about 113 the echoes always die away; from about 115 to 127 they build up on their
own into a held drone, kept in bounds by the echo's own saturation, as an analog or tape echo does when its
regeneration is turned up. With the PHASER's feedback and a long REVERB on as well, ANA's drone can grow up to the
output limiter, which then holds its peaks. DIG's echoes always die away. Turn FEEDBK down (the drone then dies away) or switch the
delay off (its tail always ends) to stop it.

Once the last echo has died away, the delay comes fully to rest: nothing is left in it, and TIME then jumps straight
to its new value (on ANA too), so the next notes' echoes come evenly spaced at once.

Switching the delay off or on while echoes ring does not click: the echoes already on their way ring out in their own sound. Switching to or from TAPE while echoes ring fades the old type out, then the new one in. **SEL** switches the delay off and
back on to the type it last used (TAPE too). Over MIDI, CC 88 picks the type in the card's order: 0–31 OFF, 32–63 DIG,
64–95 ANA, 96–127 TAPE.

### REVERB

![REVERB](manual/img/reverb.png?v=e78cd47a)

The reverb, the last effect. It has three types: **HALL**, **PLATE** and **INFINITE**. Its second page, **REVERB 2**, has the pre-delay and three more controls. MIX can also be put on a
PERFORM knob (REVERB on ASSIGN).

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **TYPE** | **OFF**, **HALL**, **PLATE** or **INFINITE** (below). OFF stops what goes into the reverb and lets the tail ring out. Switching it on with MIX at 0 gives MIX a starting amount. A new type takes over at once: the old tail fades out in a few milliseconds and the new type starts empty, what goes into it fading in as quickly (no step under a ringing chord) |
| K2 | **MIX** | Dry / reverb: from 0 (**DRY**, no reverb; the tail rings out) to the middle the dry sound stays whole and the reverb comes up; at the middle (**50/50**) both are whole; from there to the top the reverb stays whole and the dry sound goes out, so at 127 (**WET**) only the reverb plays. With SIZE on AUTO (REVERB 2), more MIX also makes the space bigger on HALL and PLATE (on PLATE once the tail has died away; on INFINITE MIX is the level only) |
| K3 | **DECAY** | How long the tail rings. HALL: 5.0 (the default), 0 about half as long, 10.0 about twice. PLATE: from under a second to about 6 s. INFINITE: from about 4 s to a minute; from 120 (**SUSTAIN**) the tail stops fading and what you play piles up on it, and at the very top, 127 (**FREEZE**), the tail holds exactly as it is and what you play stays dry |
| K4 | **TONE** | The tail's treble: darker (more damping) or brighter (less); +0.0 (the default) in between. On PLATE it also darkens what goes in |

The types:

| Type | The sound |
| --- | --- |
| **HALL** | A concert hall |
| **PLATE** | A studio plate: dense from the first moment, bright, with no echoes you can pick out. Good for a ballad or a close, polished sound |
| **INFINITE** | A huge space that no room has: very long, slowly moving tails that pile up into a pad. At DECAY SUSTAIN (120–126) the tail no longer fades: every note adds to it, up to a ceiling. At FREEZE (127) what is ringing holds, without growing or fading, while you play on top of it dry (the dry sound whole at any MIX, so it is heard even at WET). Turn DECAY down from either and the tail dies away again |

![REVERB on INFINITE: DECAY at the top reads FREEZE (120–126 read SUSTAIN)](manual/img/reverb-inf.png?v=68cc70ab)

When the reverb is OFF, a REVERB knob on PERFORM shows **OFF**; turning it up there switches the reverb on with the
type you used last.

On the FM-1 and the SMK-37 every type runs at half the sample rate (on the Move at the full rate:
[MOVE.md](MOVE.md#reverb)). Bright notes stay clean in the tail: they do not fold back into it as faint, out-of-tune
tones.

Over MIDI: CC 95 TYPE (0–31 OFF, 32–63 HALL, 64–95 PLATE, 96–127 INFINITE), 91 MIX, 92 DECAY, 93 TONE. DECAY and
TONE glide when moved; MIX moves in small steps (every 32 samples, too small to hear).

### REVERB 2

![REVERB 2](manual/img/reverb2.png?v=e7156865)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **PRE-DELAY** | A gap before the reverb starts, 0–80 ms, so the notes stay clear in front of the reverb |
| K2 | **SIZE** | How big the space is. **AUTO** (0, the default) lets MIX set the size. On PLATE the size waits while a tail rings and follows MIX once the plate is silent (a preset sets its size at once), and on INFINITE AUTO is a fixed 5.0, so turning MIX never bends a ringing tail's pitch; 0.1–10.0 fixes it, small to large (on PLATE the plate's size, on INFINITE the space's). Turned under a ringing tail on PLATE or INFINITE, the old size fades into the new one (in 1 s on PLATE, 0.19 s on INFINITE), with no bend and no click |
| K3 | **MOD** | How much the tail moves: a slow drift that keeps long tails from sounding metallic. 5.0 is the default; 0 holds still, 10.0 moves twice as much. On INFINITE it is the slow wander of its lines |
| K4 | **LOW CUT** | Takes the bass out of what goes into the reverb, so long tails do not muddy the low notes: **OFF** (the default) or 20–800 Hz |

Over MIDI: CC 94 PRE-DELAY, 73 SIZE (0 = AUTO), 68 MOD,
69 LOW CUT (0 = OFF).

### TEMPO

![TEMPO](manual/img/tempo.png?v=0c55d226)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **BPM** | Tempo, 40–240: a slow turn steps 0.1 BPM (a tapped 120.1 turns down to 120.0), a fast turn 1 to 4 BPM a click. **PLAY** taps it (from the third tap) |
| K2 | **TREM SYNC** | The tremolo locked to the tempo (FREE = its own RATE) |
| K3 | **PHA SYNC** | The phaser locked to the tempo |
| K4 | **DLY SYNC** | The delay locked to the tempo |

### SCALE

![SCALE](manual/img/scale.png?v=3bf2dbf5)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **MODE** | **OFF**; **SNAP** (every key plays: an out-of-scale note plays the nearest note of the scale); **DEGREE** (the white keys walk the scale, the black keys are silent) |
| K2 | **SCALE** | Major, minor, dorian, mixolydian, lydian, phrygian, harmonic and melodic minor, pentatonic, minor pentatonic, blues |
| K3 | **ROOT** | The scale's key |
| K4 | **TRANSP** | Transpose ±24 semitones |

MODE and TRANSP act on the FM-1's own keys. Notes from USB-MIDI and the TRS jack play as sent: not moved onto
the scale, not transposed. One exception: a **DIATONIC** / **DIA 7TH** chord ([CHORD](#chord)) is built on the
scale from any source, so a MIDI note out of the scale plays the chord of the nearest scale note.

### CHORD

![CHORD](manual/img/chord.png?v=318f8751)

Chord mode: **one key plays a whole chord**. Press **EDIT** to come here, and **EDIT** again to switch chord mode
on / off (it comes back with the last chord type, MAJ the first time; the EDIT light shows it).

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **TYPE** | **OFF**; **DIATONIC** / **DIA 7TH**: the chord (triad / seventh) that belongs to the key and scale set on the SCALE page, so in C major D plays Dm, G plays G, B plays Bdim; or a fixed shape on every key: **MAJ**, **MIN**, **7**, **MAJ7**, **MIN7**, **SUS2**, **SUS4**, **ADD9**, **DIM**, **AUG**, **6**, **MIN6** |
| K2 | **INVERSION** | **ROOT**, **1ST**, **2ND**, **3RD** (the lowest notes moved up an octave; on a three-note chord 3RD is the root position an octave up) |
| K3 | **VOICING** | **CLOSE**; **OPEN** (the second note up an octave, wider); **+BASS** (the root added an octave below) |
| K4 | **STRUM** | 0 to 60 ms between the notes, low to high, like a strum |

It works with the scales (with SNAP the key first moves onto the scale), with notes from USB-MIDI, with the
arpeggiator (which then arpeggiates the chord) and with the sequencer (which records the chord's notes).

### ARPEGGIO

![ARPEGGIO](manual/img/arp.png?v=56fc9fc9)

Hold a chord and the arpeggiator plays its notes one at a time, in time with the tempo (tap tempo and MIDI clock
too). Press **ARP** to come here, and **ARP** again to switch it on / off (the ARP light shows it).

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **MODE** | **OFF**, **UP**, **DOWN**, **UP-DN** (up and back down), **ORDER** (the order you played the notes), **RANDOM** |
| K2 | **RATE** | The note value: 1/4 (one note per beat), 1/8, 1/8T, 1/16, 1/16T, 1/32 |
| K3 | **OCTAVES** | 1 to 4: the pattern repeated octaves up |
| K4 | **GATE** | How long each note sounds: 10 % short and plucked, 100 % legato, in 5 % steps (a value between steps, set over MIDI, moves to the next step in the direction you turn) |

Up to 16 notes; each note of the arpeggio plays at the velocity of the key it comes from.

It plays while you hold the keys. **SEL** switches **HOLD** (the latch) on / off: on this page, and on every page
while the arpeggiator is on (the DELAY shortcut comes back when you switch it off; the DELAY page's hint says
SEL: ARP HOLD meanwhile). The SEL light shows HOLD, and so does the bottom line here. While the arpeggiator is on,
**PLAY** is tap tempo on every page, SEQUENCER included (to start the sequencer then, send MIDI CC 60, or a MIDI Start with CLOCK
on EXT, or switch the arpeggiator off first); **EDIT** stays the CHORD page and chord mode. With HOLD on, play a chord and let go, and the arpeggio keeps going with those notes; the next
chord you play (after letting go of every key) replaces them, and keys you add while others are still held join the
pattern. Switching HOLD off stops the notes you are no longer holding. The sustain (REC) stays the piano's sustain
pedal. It works with the scales (the notes are already on the scale) and with notes from USB-MIDI. The
settings belong to the FM-1, not to a preset; ARP RATE and ARP GATE can also be put on a PERFORM knob.

### SEQUENCER

![SEQUENCER](manual/img/seq.png?v=c0faf5f4)

A **pattern recorder**: play notes or chords (chord mode too) and they loop, quantized, while you keep adding and
editing. The screen is made to be read at a glance: the top line shows where the loop is (**BAR 2/4 . 3** = bar 2
of 4, beat 3); the chord or note playing **now** is in big letters (D MIN7, C4...), with what comes **next** and
where under it; and the bar playing is shown as **16 big cells** (16ths, in two rows of 8): a filled cell is where
notes start, a cell with a band is where they are still held, the white one is where the loop is.

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **BARS** | The loop's length, 1 to 16 bars (notes past the end are kept and come back if you make it longer) |
| K2 | **QUANT** | **OFF**, **1/4**, **1/8**, **1/16**, **1/8T**, **1/16T**: the grid the notes snap to as they play. It never changes what you recorded, so you can switch it at any time and hear the pattern tighten or loosen |
| K3 | **SWING** | 50 % (straight) to 75 %: pushes the off-beat 1/8s or 1/16s |
| K4 | **EDIT** | Turn **left: UNDO** the last pass you recorded (again: the one before), or, with the cursor on a step, **DELETE** that step's notes. Turn **right: ERASE** on / off: while it plays, hold keys and their notes are removed as the loop passes them |

- **Look through it, step by step:** on this page **ALGORITHM** moves a cursor (a white frame) one 16th at a time,
  across the bars, and **PRESETS** jumps a whole bar. The top line shows where (**BAR 2/4 . 3.2** = bar 2, beat 3,
  second 16th) and the big letters show what starts on that step ("-": nothing). Turn **EDIT left** there to
  **delete** that step's notes. While the loop plays, the view goes back to following it 4 s after you stop turning.
  (On every other page ALGORITHM is the TYPE and PRESETS the presets, as always.)
- **PLAY** starts and stops the loop. Stopping takes everything back to the start: the loop and the cursor go to
  **bar 1, step 1** (nothing is erased).
- **SEQ** switches recording on / off (the SEQ light blinks).
  - **Playing (live):** every pass adds what you play on top (overdub), quantized; the loop never stops. Arm REC, then
    press PLAY to start. Each note keeps the length it sounded: a note let go under the sustain (REC or a pedal) is
    recorded until the sustain lets it go, or until you strike it again; a note held over the loop's end goes on
    into the next pass; a note held longer than the whole loop plays the whole loop. QUANT moves only where notes
    start, never how long they are. (The pattern does not record the sustain itself: it plays back without it.)
  - **Stopped (step by step):** what you play goes on the **cursor's step**, as long as the QUANT grid (1/16: one
    step, 1/8: two, 1/4: four); let go and the cursor moves on by that much. Keep the keys held and turn
    **ALGORITHM** to make that note or chord longer (LENGTH n STEPS); turn ALGORITHM without playing to leave a rest.
    UNDO takes back the last step you entered.
- **Hold SEQ** for a second: **clear** the whole pattern.
- **Limits:** 4/4, up to 448 notes per pattern (96 steps per beat inside), 32 sounding at once. A new FM-1 starts
  with 4 bars, QUANT OFF and SWING 50 %; SWING acts on the 1/8 and 1/16 grids.

Press **SEQ** to come here, from any page. The pattern goes through the
arpeggiator when it runs, plays the effects like your hands do, and is kept on the FM-1 when you switch off (it is
stored when the loop is stopped). Its second page, **SEQUENCER 2**, sets how often each step plays.

### SEQUENCER 2

![SEQUENCER 2](manual/img/seq2.png?v=9e3c85ed)

The sequencer's second page, right after SEQUENCER (turn **SELECT** one page on). It makes a pattern change from pass
to pass: each step can play every time, or only now and then.

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **STEP** | The step you are setting, one 16th at a time, across the bars: **2.3.4** = bar 2, beat 3, fourth 16th. It is the same cursor ALGORITHM moves on SEQUENCER, so a step you looked at there is still chosen here, and back |
| K2 | **CHANCE** | How often the notes starting on that step play on each pass of the loop: **100 %** (the default: every pass, as before) down to **10 %**, in steps of 10 %. **-**: nothing starts on that step |

- **How to use it:** record a pattern, turn **STEP** to a step with notes (CHANCE shows a value, not "-"), then turn
  **CHANCE** down. At 50 % the step plays on about half the passes, at random.
- A chord on one step plays whole or not at all: one roll per step per pass, never some of its notes. Each time
  the sequencer starts, the rolls start anew, so no two runs are the same.
- The steps' CHANCE is saved with the pattern. Patterns made before play exactly as they did (every step at 100 %).
  Notes you record later on a step start at 100 %; CHANCE then shows the highest one, and turning it sets the whole
  step again.

### ASSIGN

![ASSIGN](manual/img/assign.png?v=6086a4b6)

Choose what each PERFORM knob plays: K1 here sets what K1 on PERFORM does, and so on. ASSIGN sits near the end of
the pages, just before SETUP (the hint on PERFORM says so). Each knob can play any of:
TREM/WAH, PHASER, CHORUS, DELAY, REVERB, DRIVE, COMP THR, COMP MKUP, TREM RATE, TREM SHAPE, PHA SPEED, PHA FEEDBK,
CHO SPEED, DLY TIME, DLY FEEDBK, DLY TONE, TONE, BARK, BELL, HAMMER, DECAY, RELEASE, NOISE, KEY VEL, LEVEL, ARP RATE,
ARP GATE, FILTER, FILT RESO, FILT LFO and LFO RATE. The
choice is kept when you switch off (it belongs to the FM-1, not to a preset). Out of the box the four knobs are
DRIVE, FILTER, DELAY and REVERB.

### SETUP

![SETUP](manual/img/setup.png?v=4a19d032)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **DLY TONE** | The delay's echo colour |
| K2 | **LEVEL** | This preset's volume, −12 to +11.8 dB, saved with the preset |
| K3 | **USB VOL** | **KNOB**: the USB audio follows the MASTER knob, as the headphones do. **FIXED**: the USB audio always comes at full level, whatever the knob (and headphones plugged in) do; the headphone jack still follows MASTER |
| K4 | **USB HOST** | **OFF**: the USB port is the computer's (USB-MIDI, USB audio, updates). **ON**: it hosts [a USB keyboard](#a-keyboard-on-the-usb-port-usb-host) instead. Never saved: every start is OFF. The FM-1 only |

The bottom line shows the name and the version installed, the battery's reading (BAT, the raw value the battery
segments are worked out from), and how busy the audio engine is (its time per block, in µs; useful in a bug
report).

### MIDI

![MIDI](manual/img/midi.png?v=3806bd7d)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **CHANNEL** | **ALL** (the default: every channel is played) or **1–16**: only that channel is heard (notes, CCs and program changes; clock, Start and Stop always are), from USB-MIDI and from the TRS jack alike, and the FM-1 sends its notes and CCs on it (on ALL it sends on 1) |
| K2 | **TRS IN** | **ON** / **OFF**: MIDI from the 3.5 mm TRS MIDI input (for a DAWless setup: a keyboard, a sequencer, a drum machine's clock) |
| K3 | **CLOCK** | **INT**: its own tempo, sent out as MIDI clock with Start / Stop for the sequencer ([MIDI out](#12-midi)). **EXT** (the default): follows MIDI clock from USB or the TRS jack when it comes (the tempo and the beats: section 8), and a MIDI **Start** / **Continue** starts the sequencer, **Stop** stops it |
| K4 | **VERSION** | The Frodhes version installed (a release's number, such as 0.9.10; a development build shows **DEV** and the first digits of its commit). Read only: turning K4 does nothing |

Press **GLO** three times to come here (TEMPO, SETUP, MIDI). Everything MIDI does, it does the same from USB and from
the TRS jack: notes, every CC in the table below, program changes, clock, start and stop.

### DISPLAY

![DISPLAY](manual/img/display.png?v=a29720d6)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **COLOR** | The screen's colour, 27 steps: **AMBER** (the default), then 25 pastel hues around the colour wheel: PEACH, CORAL, ROSE, PINK, ORCHID, MAUVE, PURPLE, VIOLET, LILAC, IRIS, BLUE, DENIM, SKY, OCEAN, CYAN, AQUA, MINT, JADE, GREEN, LEAF, LIME, PEAR, LEMON, GOLD, MANGO, and last a full **RED**. Every page is drawn in it: the title, the fader fills and edges, the lit selector blocks |
| K2 | **BRIGHTNESS** | For a dark room: **10** (full) to **1** dims the whole panel together, the screen (its colours and its text alike) and every light, keys and buttons alike (10 is full brightness; below it the keys sit a little under the buttons, and every step changes both). The backlight itself is fixed, so black stays as it is and the screen's contrast falls at the low steps |
| K3 | **LEDS** | Which keys light: **OFF** none; **PLAYED** a key while its note sounds; **ROOTS** (the default) the played keys, and while a scale is on its root keys glowing faintly as landmarks, never brighter than a played key; **ALL** every key lit, a light for playing in the dark; a key goes dark while its note sounds; **SCALE** as ALL, but only the keys of the scale lit (SCALE page): the keys, white and black, whose own note is in the scale, in SNAP and DEGREE alike; a played scale key goes dark, and the keys outside the scale stay dark even when pressed; with no scale on it looks as ALL |
| K4 | **PLAY LED** | **BEAT** (the default): PLAY blinks on the beat (synced effects, the arpeggiator, the sequencer, MIDI clock). **OFF**: PLAY's light stays dark, for a dark stage; everything else lights as before (SEQ still blinks while the sequencer records). Turn left for OFF, right for BEAT |

Press **GLO** four times to come here (TEMPO, SETUP, MIDI, DISPLAY). All four are kept with the settings, not with
a preset, so they stay as you set them whatever sound you load. Its second page, **DISPLAY 2**, sets the key lights
under the sustain.

### DISPLAY 2

![DISPLAY 2](manual/img/display2.png?v=f648cb52)

The key lights' second page, right after DISPLAY (turn **SELECT** one page on; it is the last page).

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **SUSTAIN LEDS** | What a key shows with LEDS on **ALL** or **SCALE** (where a key goes dark while its note sounds) once you let it go and the sustain keeps its note ringing. **DARK** (the default, as before): the key stays dark until the sound stops. **LIT**: the key lights again as soon as you let it go, so the map of the keys stays readable with the sustain on. A held key is dark either way. With LEDS on PLAYED or ROOTS it changes nothing |

K2-K4 are empty. SUSTAIN LEDS is kept with the settings, not with a preset.

## 5. VIBES and MARIMBA: the bar instruments

Two of the TYPEs are struck bars instead of an electric piano: **VIBES**, the vibraphone, and **MARIMBA**. They share one
engine and the same VOICE cards, each with its own bars, tubes and mallets; VIBES has a damper and a motor, MARIMBA
neither (its VOICE 2/3's second card is **MUTE**, the player's hand). Over MIDI, CC 79 picks between them.

### VIBES: the vibraphone

Turn **ALGORITHM** (or the TYPE card) to **VIBES** and the FM-1 plays a vibraphone: aluminium bars struck with
mallets, each with its tuned tube underneath, and the motor that gives the vibraphone its pulsing shimmer. Like the
electric piano it is computed, not sampled: the bar's own modes (the fundamental and its tuned overtones, about 4 and 10
times higher), the tube that takes a moment to build up under the bar, and the motor's discs. Switching between an
electric piano type and VIBES fades out what is still ringing, held notes too; a note still held plays again on the new type
the next time it is struck (a MIDI note-on, or a key on the same note).

![The main page on VIBES](manual/img/piano-vibes.png?v=f36967b1)

The main page's middle cards belong to the engine: on VIBES they are **MALLET** (the same as VOICE 1/4's MALLET)
and **MOTOR** (on / off, the same as VOICE 3/4's first card); on an electric piano type they are **TONE** and **BELL** (DRIVE
and REVERB have their own pages).

VIBES was set about **2.5 dB louder** than the electric piano types: a struck bar is peakier than an electric piano note, so at the same
loudness it sounded weaker and came out closer to the headphone jack's hiss. The limiter still keeps big chords from
clipping. VIBES itself is unchanged in 0.9.10, but the electric piano is new and louder in the middle and the top of the
keyboard, so the balance now depends on the register. VIBES minus the default electric piano, notes at velocity 100:

| Notes | 0.9.10 | 0.9.9 |
|---|---|---|
| A3-E4-A4 chord | +0.1 LU | +2.0 LU |
| C2 + E2 | +2.1 LU | +2.3 LU |
| D4 + F#4 | +2.5 LU | +2.7 LU |
| E5 + A5 | -2.0 LU | +2.5 LU |
| E6 + C7 | +1.9 LU | +2.4 LU |

VIBES has its own VOICE pages, three of them: **VOICE 1/4** (the strike), **VOICE 2/4** (how the bars ring and stop)
and **VOICE 3/4** (the motor), then the [velocity page](#voice-33-velocity), VOICE 4/4. VOICE 1/4 acts on the next strike (a ringing bar keeps the strike that started it, as
a real one does).

![VOICE 1/4 on VIBES](manual/img/voice1-vibes.png?v=c6b46b88)

| Knob | Card | What it does on VIBES |
| --- | --- | --- |
| K1 | **STRIKE** | Where the mallet hits the bar: **CENTRE** (left end), a fuller, rounder fundamental with the 10th partial and no 4th; **L/3** (the middle of the knob, the usual spot), the 4th partial back; toward the **EDGE** (right), off the centre line, the bar's twisting modes ring in: metallic and slightly out of tune |
| K2 | **MALLET** | How hard the mallet is: **SOFT** (0) a dark, round, almost pure fundamental with a soft onset, even when you play hard; **YARN** (42) round and warm, the overtones held back; the middle (64, the default) the usual vibes sound; **CORD** (85) clearer, the 10th partial rings; **RUBBER** (127) hard and bright, bell-like, with a click. The card shows the mallet's name, or a number between two of them. The low bars show the soft mallets apart best, the middle and high bars the hard ones |
| K3 | **TUBE** | How much the tube rings with the bar: 0 is a bare bar (about 6-7 dB quieter than the middle, thin, rings longer, no bloom); up is a fuller, warmer, louder note that blooms just after the strike and dies sooner, as on a real vibraphone (the right end about 3-4 dB over the middle) |
| K4 | **WEIGHT** | The mallet's weight: light is brighter, quicker and quieter; heavy is darker, with more body (about 6 dB louder at the top than at the bottom). How hard you play (KEY VEL, MIDI velocity) stays the strike's speed: a harder strike is louder and brighter (the overtones come up), a soft one round |

![VOICE 2/4 on VIBES](manual/img/voice2-vibes.png?v=be7f6eae)

| Knob | Card | What it does on VIBES |
| --- | --- | --- |
| K1 | **RING** | How long a struck bar rings: from a quarter to about four times the normal time |
| K2 | **DAMPER** | How firmly the damper stops the notes when you let go: soft lets them fade, firm stops them short |
| K3 | **NOISE** | The mallet's contact and the damper's touch (at the key-up under the note up to NOISE 48; above 48 it grows into a clear knock at the end of the note at 127) |
| K4 | **TUNE** | Fine tuning, ±50 cents (many vibraphones are tuned to A = 442 Hz: +8) |

**The pedal** works like the electric piano's sustain: **REC** (hold, or tap to latch) or a sustain pedal over MIDI (CC 64,
half-pedal too). Without it the damper stops each note when you let go.

### The motor: on and off

The motor (the vibrato's pulse) is part of the vibraphone, not an effect: it has VIBES' last VOICE page,
**VOICE 3/4**, right after VOICE 2/4 in the SELECT order. The page is there only while the TYPE is VIBES (on the other
types SELECT goes from VOICE 2/3 to the velocity page, VOICE 3/3).

- **On by itself:** turning the TYPE to VIBES (ALGORITHM, the TYPE card or CC 79) starts the motor at its default:
  DEPTH 8.7, 3.5 Hz, a clear, regular pulse.
- **Off and on:** on VOICE 3/4, **K1** turns it **OFF** or **ON**. Switched off there, it stays off: changing the
  TYPE to an electric piano and back to VIBES does not start it again (and the choice is saved), until K1 turns it on.
- **Presets keep theirs:** loading a preset is not a TYPE change: **F13 VIBES** has the motor on, **F14 VIBES
  ECHO** has it off, and a user preset saved with the motor off stays off.
- **The electric piano types** have no motor: going back to one leaves no tremolo running (TREM/WAH stays as it was).
- **The level** stays the same with the motor on or off, from the strike to the end of the note: the discs close
  the tubes' sound part of each turn and the motor makes up for what they take, while the bar rings exactly as long
  as with the discs open. Switching the motor on or off under a held chord starts or stops the pulse without a jump
  in level.
- **TREM/WAH** (the LFO button) is the same effect on VIBES as on the electric pianos and can run on top of the motor.
- **Over MIDI:** CC 47 ON (≥ 64), 48 DEPTH, 49 SPEED, 50 SHAPE, 51 SYNC.

![VOICE 3/4 on VIBES: the motor](manual/img/voice3-vibes.png?v=40a3ef98)

| Knob | Card | What it does |
| --- | --- | --- |
| K1 | **MOTOR** | **ON** / **OFF**; it fades in and out over about 50 ms, so switching never clicks |
| K2 | **DEPTH** | How far the discs close the tubes: a gentle pulse to a deep throb (the default 8.7 gives about 8 dB from F3 to F6, full depth about 10–11 dB) |
| K3 | **SPEED** | The motor speed, 0.5–10 Hz (about 3.5 Hz is classic). With a SYNC set over MIDI (CC 51) it shows the note value and follows the tempo |
| K4 | **SHAPE** | How sharply the discs open: soft is a smooth pulse, sharp a shorter, more pointed one |

As on a real vibraphone the motor works on the tubes, so it pulses the ringing note and leaves the high overtones
and the strike alone. (Real discs held closed also let a bar ring longer; Frodhes keeps the ring the same with the
motor on, so turning it on or off never changes the level or the length of a note.)

### Range, presets, polyphony

**The range.** A concert vibraphone has three octaves, **F3 to F6**; that is where VIBES is measured against the real
instrument. Every other MIDI note plays too, extended from the same physics. The FM-1's keys (F3–G5) sit in the
vibraphone's range.

**Presets:** **F13 VIBES**, dry (a softer mallet, the motor slower, at 2.6 Hz, and a little shallower, a gentle
compressor, a trace of hall) and **F14 VIBES ECHO** (motor off, a cord mallet, a longer ring, a light chorus, a tape
echo on the tempo and a plate).
**Polyphony:** 10 notes, as the electric pianos.

### MARIMBA

Turn **ALGORITHM** (or the TYPE card) to **MARIMBA** and the FM-1 plays a concert marimba: rosewood bars struck with
yarn mallets, each over its tuned tube. It is the same kind of instrument as the vibraphone, computed the same way
(the bar's own modes, here tuned 1 : 4 : 10, the tube, the mallet's contact), but it sounds very different: wood
instead of aluminium, a warm, short note. A note rings for about **1.7 s at C2, 0.7 s at C4, 0.3 s at C6 and a
tenth of a second at C7** (the default cards, until it is 60 dB down). Below C4 the long tubes make the notes ring
**longer** and **bloom**: the low note swells for a moment after the strike (about 0.15 s at C2, 0.05 s at C4); from
C5 up the note starts at its loudest. A marimba has **no damper and no motor**: a note rings out by itself, and the
player stops it with a hand. Switching between VIBES and MARIMBA (or an electric piano type) fades out what is still ringing,
held notes too; a note still held plays again on the new type the next time it is struck.

![The main page on MARIMBA](manual/img/piano-marimba.png?v=7c1cef9c)

The main page's middle cards on MARIMBA are **MALLET** (the same as VOICE 1/3's MALLET) and **TUBE** (VOICE 1/3's
TUBE). MARIMBA has two VOICE pages, **VOICE 1/3** (the strike) and **VOICE 2/3** (how the bars ring and stop), and no
motor page: SELECT goes from VOICE 2/3 to the [velocity page](#voice-33-velocity), VOICE 3/3. VOICE 1/3 acts on the next strike.

![VOICE 1/3 on MARIMBA](manual/img/voice1-marimba.png?v=63ef1121)

| Knob | Card | What it does on MARIMBA |
| --- | --- | --- |
| K1 | **STRIKE** | Where the mallet hits the bar: **CENTRE** (left end), a fuller, rounder fundamental; **L/3** (the middle of the knob, the usual spot); toward the **EDGE** (right), the bar's twisting modes ring in. It is heard most on the low and middle bars; on the top bars the mallet barely excites anything but the fundamental, wherever it hits |
| K2 | **MALLET** | The mallet: **SOFT** (0) soft yarn, a dark, round note even when you play hard; **MED** (42) medium yarn; the middle (64, the default, shown as 5.0) between medium and hard yarn; **HARD** (85) hard yarn, clearer, the overtones ring; **RUBBER** (127) a bright, hard, almost xylophone-like click. The card shows the mallet's name, or a number between two of them |
| K3 | **TUBE** | How much the tube rings with the bar: 0 is a bare bar (quieter and thinner, no bloom); up is a fuller, louder note. Below C4 the tube also makes the note ring longer and bloom just after the strike; higher up, as on a vibraphone, it makes the note louder and shorter (at the top about a third shorter) |
| K4 | **WEIGHT** | The mallet's weight: light is quieter, heavy louder, with more body. How hard you play (KEY VEL, MIDI velocity) stays the strike's speed: a harder strike is louder and brings the overtones up |

![VOICE 2/3 on MARIMBA](manual/img/voice2-marimba.png?v=5f1a4009)

| Knob | Card | What it does on MARIMBA |
| --- | --- | --- |
| K1 | **RING** | How long a struck bar rings: from a quarter to about four times the normal time (the low notes' tube too). Above the middle (64) the notes are also turned down as RING rises, so that the hardest strike still stays just under full scale: the low ones the most (at 127 about 6 to 9 dB from C2 to G3, 3 dB at C4, under 1 dB from C6 up). So from about 72 up RING makes the low notes ring longer rather than louder; at 64 and under nothing changes |
| K2 | **MUTE** | The player's hand when you let go of a key: **0** (MUTE 0.0) lets the note ring out as on a real marimba; up, the hand stops it sooner; at 10.0 it is 60 dB down well within a tenth of a second |
| K3 | **NOISE** | The mallet's contact: a soft tick at the start of the note (no damper, so nothing at the key-up). From 64 up the tick grows a little faster, so at 127 it stands out on the highest notes too |
| K4 | **TUNE** | Fine tuning, ±50 cents (many marimbas are tuned to A = 442 Hz: +8) |

**MUTE, not DAMPER.** On VIBES the second card of VOICE 2/4 is the DAMPER, the felt bar that stops the notes when you
let go. A marimba has no damper, so on MARIMBA the same card is **MUTE**: how firmly your hand stops a note at the
key-up. MUTE 0 means no hand: every note rings out. It is the same setting underneath (MIDI CC 103, saved with the
preset), shown and heard for the instrument you play. Turning the TYPE to MARIMBA keeps the card where it was (the
other factory presets have it at 5.0: on MARIMBA a half mute); the MARIMBA presets start at 0.

**The pedal** keeps its meaning: held (**REC**, or CC 64 over MIDI, half-pedal too), the hand never lands, whatever
MUTE says; let go, MUTE decides. **All Notes Off** (CC 123 / 120) stops everything, MUTE 0 too.

**No motor.** The motor belongs to VIBES. On MARIMBA its MIDI CCs (47-51) are accepted and kept for VIBES, and change
nothing in the marimba's sound.

**MARIMBA's level.** MARIMBA is set **2.5 dB louder** than the electric piano types, as VIBES. But every marimba strike is
held under **−0.5 dBFS** (the top bars are rolled off and RING has its ceiling, so the hardest strike never reaches
the limiter), and that keeps a chord lower: an A3-E4-A4 chord at velocity 100 reads about **3.2 LU under**
STAGE 77 (0.9.9: 1.5; MARIMBA is unchanged, the 0.9.10 electric piano is louder).

**The range.** A concert marimba has five octaves, **C2 to C7**; that is where MARIMBA is measured. Every other MIDI
note plays too (A0-C8), extended from the same physics. The FM-1's keys (F3–G5) sit in the marimba's middle.

**Presets:** **F15 MARIMBA**, dry (the default mallet and tube, MUTE 0: rings out, a gentle compressor, a trace of
hall) and **F16 WOOD ECHO** (a hard yarn mallet, heavier, MUTE 0, a light chorus, a digital echo on the tempo and a
hall). **Over MIDI:** CC 79 from 96 to 127 selects
MARIMBA (0–95 VIBES); Program Change 14 / 15 loads F15 / F16. **Polyphony:** 10 notes, as the electric pianos.

## 6. Presets

![Browsing presets](manual/img/browse.png?v=0757e8ef)

Turn **PRESETS** to browse: **F01–F23** are the factory sounds (F13 and F14 are VIBES, F15 and F16 MARIMBA, F20 to F23 WHURLI), **U01–U16** your own, after F23. A preset loads when you stop
turning (after 0.4 s). If you did not mean to, **hold SAVE** (0.7 s) to go back to the sound you had before the
last load (the top line names it again); hold it again to return (redo). The first time Frodhes
starts (or if its settings are ever lost), it plays **F01 STAGE 77**.

| | | | |
| --- | --- | --- | --- |
| F01 STAGE 77 | F02 SUITCASE | F03 EARLY FELT | F04 BELL DYNO |
| F05 WARM 77 | F06 PUNCH 77 | F07 BALLAD | F08 SUIT TREM |
| F09 70S PHASER | F10 FUNK WAH | F11 RESO SWEEP | F12 LUSH CHO |
| F13 VIBES | F14 VIBES ECHO | F15 MARIMBA | F16 WOOD ECHO |
| F17 TAPE ECHO | F18 DREAM | F19 WARM DRIVE | F20 WHURLI |
| F21 REED GROWL | F22 REED TREM | F23 REED SOFT | |

**New in 0.9.10: the factory presets changed, and so did some of their numbers.** Every electric piano preset was
voiced again (its tone, bark, bell, hammer and decay, its compressor and its reverb), and four are new: F05 WARM 77,
F06 PUNCH 77, F12 LUSH CHO and F19 WARM DRIVE. SUIT TREM moved from F05 to F08. DRIVEN 77, DYNO 80S, AUTO WAH and RADIO
are gone (save one to a user slot under 0.9.9 before you update if you want to keep it). A program change, a saved
song or a setup that calls F05, F06, F08, F12 or F19 by its number now gets the new preset there, and an FM-1 whose
last sound was one of those starts with the new one. Your user presets U01-U16 do not change.

The dry presets play the model as it is (F01-F04, one for each electric piano TYPE, F13 VIBES and F15 MARIMBA: a gentle
compressor and a little room); the others add effects. Every preset has the compressor on, set for glue rather than
squash, and nearly every one has a little reverb, HALL or PLATE, with LOW CUT at 100-200 Hz so the bass stays out of
the tail.

| Preset | What it is |
| --- | --- |
| F01 STAGE 77 | The stage piano: a bright tone, the bell full, the bark lower, a trace of hall (the sound Frodhes starts with) |
| F02 SUITCASE | The suitcase piano: its cabinet, no vibrato, a gentle compressor, the TONE up for brightness over its round voice, a soft hammer, a trace of hall |
| F03 EARLY FELT | The early felt-hammer piano: its soft onset, a bright tone, a gentle compressor, a trace of hall |
| F04 BELL DYNO | The bell voicing as it is, a short plate |
| F05 WARM 77 | A warm stage piano: a gentle compressor, the tone and the bark a little up, a little hall |
| F06 PUNCH 77 | A punchy stage piano: the hammer full, the bark and the bell up, a bright tone, a fast gentle compressor, a hall |
| F07 BALLAD | Rounder (less tone and bell), a slow chorus, a soft quarter-note digital echo and a long plate behind a short pre-delay |
| F08 SUIT TREM | The suitcase piano with its stereo vibrato (PAN, 4.5 Hz), a little warmth and a vintage plate |
| F09 70S PHASER | A slow, deep phaser with feedback on a bright piano with a light BHLUE amp breakup, a dark quarter-note analog echo |
| F10 FUNK WAH | A compressor, the bark up, the TSH8 drive (its mid hump, tight lows) and the touch wah: harder playing opens it; a small room |
| F11 RESO SWEEP | A piano driven through OHCD into the resonant low-pass, its LFO sweeping it over two bars on the tempo, a clean quarter-note echo |
| F12 LUSH CHO | A lush chorus, a dotted-1/8 tape echo on the tempo and a plate |
| F13 VIBES | Dry: VIBES with a softer mallet and a slower motor, a gentle compressor that lets the mallet through, a trace of hall |
| F14 VIBES ECHO | VIBES without the motor, a cord mallet and a longer ring, a light chorus, a dotted-1/8 tape echo on the tempo and a bright plate |
| F15 MARIMBA | Dry: the marimba as it is, ringing out, a gentle compressor, a trace of hall |
| F16 WOOD ECHO | MARIMBA with a hard, heavy mallet, a light chorus, a dotted-1/8 digital echo on the tempo and a hall |
| F17 TAPE ECHO | A bright piano (the bark low) into the tape echo, dotted 1/8 on the tempo, a plate |
| F18 DREAM | Felt hammers, a slow stereo pan, chorus, a quarter-note analog echo and a long, dark, moving hall |
| F19 WARM DRIVE | A warm KHLON drive under a chorus, a dotted-1/8 tape echo on the tempo and a plate |
| F20 WHURLI | Dry: the reed piano as it is, a gentle compressor, a trace of hall |
| F21 REED GROWL | More bark and a harder hammer, a brighter tone: the growl on every hard strike; a 3:1 compressor keeps it level, a short plate |
| F22 REED TREM | The tremolo piano: the amplitude tremolo at about 5 Hz, a moderate bark and a plate |
| F23 REED SOFT | A soft hammer, little bark, a darker tone, a slow chorus and a hall: the mellow reed piano |

The echoes and sweeps marked "on the tempo" follow the TEMPO page's BPM (120 when you start; PLAY taps it), so they
fit what you play. Each factory preset is as loud as 0.9.9's preset of the same name, measured by its loudness across
the spectrum (how loud it sounds, not only its RMS), so browsing does not jump in volume. Six play quieter, because
at 0.9.9's level hard playing reached the output limiter: F04 BELL DYNO, F12 LUSH CHO, F13 VIBES, F14 VIBES ECHO,
F15 MARIMBA and F16 WOOD ECHO. Their four-note chords at velocity 127 with the pedal stay under the limiter, and
turning VOLUME up gives the level back without the limiter's squeeze. Four presets use a drive type: F09 BHLUE, F10 TSH8, F11 OHCD, F19 KHLON.

**The starter user presets.** Until you save your first preset, U01–U09 hold nine more electric piano sounds to play or to
overwrite (an FM-1 that already has saved user presets keeps exactly those); U10–U16 start empty. They are
close to the factory presets' level, 1 to 2 LU under F01 (F01 now plays at 0.9.9's STAGE 77 level), U04 a
little over it:

| Preset | What it is |
| --- | --- |
| U01 DARK KEYS | A rounder tine, less bell and a softer hammer, a gentle compressor, a slow chorus, a dark analog echo on the quarter note and a long, dark hall |
| U02 GLASS BELL | The bell voicing, glassier and with less bark, chorus, a dotted-1/8 digital echo on the tempo and a bright plate |
| U03 FUNK COMP | The bright, barky comping piano: a firm compressor for even chords, a touch of the TSH8 drive, a small room |
| U04 DREAM PAD | Felt hammers, a long decay and release, a slow pan, chorus, a dotted-1/4 tape echo and the INFINITE reverb's long bloom (its tail still dies away) |
| U05 LO-FI | Worn tape and a small amp: a mellow OHCD drive, a closed low-pass, a dark analog slap on the 1/16 and a slow AM wobble |
| U06 HARD TREM | The amp tremolo: a near-square 6 Hz chop over a soft BHLUE breakup, a plate |
| U07 SLOW PAN | The suitcase with a wide stereo pan at about 2 Hz, a whisper of chorus, a soft analog echo and a hall |
| U08 REEDY | A reedy electric piano: the tine close to the pickup, a hard hammer, a short decay, the TSH8 drive, an AM tremolo, a tape slap and a short plate |
| U09 VELVET | The softest piano: felt hammers, the dampers softly audible, a gentle compressor, a mid-sized hall |

The first save writes them to the FM-1 with your preset; from then on they are user presets like any other.

**Saving:** press **SAVE**. The bottom line asks where; turn **PRESETS** or **K1** to pick U01–U16; press **SAVE**
again to store it, or **HOME** (or **OCT−**) to cancel. The name is made from the type and the effects that are on
("SUIT TRM PHA").

![Save mode](manual/img/save.png?v=9673d68e)

The save waits for silence: the bottom line says **SAVING...** until the sound has died away, then **SAVED**. INFINITE's SUSTAIN and FREEZE hold their tail without end, so while one of them is on the save waits and the bottom line says **SAVE WAITS: SUSTAIN ON** or **SAVE WAITS: FREEZE ON**; turn DECAY down (or change the type, or switch the reverb OFF), let the tail die away, and the save goes through. The settings are saved the same way, once it is quiet. A user
preset can be overwritten but not deleted, and browsing skips the empty ones. There is no factory reset: F01–F23 are
always there to start again from.

**What is kept, and when:**

| A preset (U01–U16) | The FM-1 itself (settings) | The pattern |
| --- | --- | --- |
| The sound: TYPE, every VOICE card, every effect and its sync, the filter and LFO, LEVEL | The setup: the preset you last loaded or saved (its number), KEY VEL, TOUCH, TUNE, TRANSP, the octave, the tempo you set by hand, CLOCK, scale, chord mode, arpeggiator, sequencer settings, PERFORM assignments, the MIDI page, USB VOL, the DISPLAY page | The sequencer's notes |
| When you press SAVE (once silent) | About 2 s after your last setup change, once the sound has died away | 1.5 s after a change, while stopped and silent |

**The sound is never saved by itself.** Switched off and on, the FM-1 plays the preset you last loaded or saved,
exactly as it is stored: what you turned since (knobs, effects, MIDI CCs) is gone, on purpose, so after a
performance you always start from the original sound. To keep a sound, SAVE it to a user preset. Turning knobs
never writes to the flash. The tempo comes back as you last set it by hand (TAP, or BPM on the TEMPO page), never as
an external MIDI clock left it (the clock's tempo is never saved). A setup change made while a MIDI clock runs is
saved the same way, about 2 s later once the sound has died away, and so is the pattern while the sequencer is
stopped: the clock keeps its tempo and its beat through the save.

So after a setup change, let the sound die away for a couple of seconds before you switch off.

This holds while a computer records the FM-1's USB audio too: the FM-1 writes its flash in short steps, so the
recording goes on undisturbed while the settings or the pattern are saved. The settings save also leaves the keys, the panel and MIDI
(USB and the TRS jack) alone: a note you play while it runs, a Program Change's preset saved a couple of seconds
later for instance, sounds at once.

## 7. Effects on and off

Each effect has its own on / off: its page button pressed twice (LFO: tremolo / wah, ENV: phaser, SEL: delay), its
K1 card on its page (chorus: EFFECT; compressor: THRESH; reverb: TYPE), or turning it up on PERFORM. Switching an effect on whose depth is 0 gives it a useful starting depth, so you always hear it.

**FX** switches the effects off at once and back on (the filter, drive, modulation, delay and reverb, with a short
crossfade), without changing any setting: compare the dry piano with your sound. The **compressor stays on**, so the
piano's dynamics and level do not change: with the effects' depths at 0, FX on and off sound the same. The header shows **BYP** while they are off. It is not saved, so the FM-1 always starts with the effects
on.

![FX bypass](manual/img/bypass.png?v=cc3f23b4)

The order of the chain: **COMP → EQ → DRIVE → FILTER → TREM/WAH → PHASER → CHORUS → DELAY → REVERB → limiter.** The limiter at the
end keeps even big chords of ten notes from ever clipping.

## 8. Tempo and sync

Tap **PLAY** three times or more in time to set the tempo, or set **BPM** on the TEMPO page. With **CLOCK** on EXT
(the default; MIDI page), Frodhes follows MIDI clock from USB or the TRS jack, and an external Start / Stop starts and
stops the sequencer (with a clock on both, the first one to run is followed and the other is ignored until the first
has been silent for half a second). The tremolo, phaser and
delay can each lock to the tempo on the TEMPO page (TREM SYNC, PHA SYNC, DLY SYNC), and the filter's LFO on the FILTER LFO
page. When one is synced, its RATE / SPEED / TIME card shows a note
value and turning it steps through them: 1/32, 16T, 1/16, 8T, 16D, 1/8, 4T, 8D, 1/4, 4D, 1/2, 1/1, 2 BAR (and 4 BAR
for the chorus, phaser and the LFO). A synced echo longer than the delay's 1.48 s plays at half (or a quarter) of
that time. PLAY blinks on the beat while anything is synced (unless PLAY LED on the
[DISPLAY](#display) page is OFF).

MIDI clock in is 24 pulses per beat, from 40 to 240 BPM (a clock outside that range is not followed: the tempo stays
where it was). With CLOCK on EXT and a clock coming in:

- **What syncs:** everything set to a note value follows the clock's tempo: the delay (DLY SYNC), the tremolo
  (TREM SYNC), the phaser and chorus (PHA SYNC, CHO SYNC), the filter's LFO (LFO SYNC; not with RETRIG on, where the
  keys restart it) and the vibraphone's motor (its SYNC), and also the arpeggiator, the sequencer and the PLAY
  light. The tempo locks after one beat of clock and follows a tempo change within about two beats. (The touch WAH
  follows your playing, not a tempo; a TAPE delay's speed settles to a new tempo over a few beats, as a tape's
  does.)
- **The arpeggiator and the sequencer play on the clock's pulses themselves**, not just at its tempo: an
  arpeggiator step on every 6th pulse at 1/16 (every 24th at 1/4), counted from Start; the sequencer moves 4 of its
  96 steps a beat with each pulse (smoothly in between, never ahead of the clock), so a pattern stays with the
  computer's or the drum machine's bars, swing and QUANT included, and records on the same grid.
- **In time with the beats:** the synced LFOs are locked to the clock's beats, not only to its tempo: each
  LFO's cycle starts on the beat (where a reset would start it: a tremolo is loudest a quarter of its cycle later),
  and a cycle longer than a beat (1/2, 1 BAR,
  2 or 4 BAR) starts on beat 1 of a bar counted from the last Start. An LFO that is out of step catches up gradually
  over a beat or a few (its speed changes by at most 1/8, so there is no jump in the sound); while nothing sounds it
  jumps into place at once. A synced delay's time glides to a new tempo without clicks.
- **Start** makes the next clock pulse beat 1 of bar 1, and starts the sequencer there (again from bar 1 if it was
  playing; a Start with no clock at all starts the pattern after 100 ms). **Continue** carries on counting from where Stop left it: the sequencer starts at that point of its
  pattern (the pattern repeating from the last Start). **Stop** stops the sequencer; the synced effects keep running
  at the last tempo. When the clock stops altogether, everything goes on at the last tempo it had. A **Song
  Position** sent while stopped (where a computer's playhead was moved to) is where Continue then goes on. Pulses
  lost on the way (a busy moment) are still counted, so the bars stay in place.
- **Without a clock** (CLOCK INT, or EXT with no clock coming), the synced LFOs lock to the FM-1's own beats the
  same way: a tap on PLAY sets where the beat is (and bar 1, for the longer cycles), Start on the sequencer too, and
  when a clock stops, its last beats go on at its tempo without a jump.
- While a clock leads, tapping **PLAY** and turning **BPM** change nothing (no jump in the tempo); **BPM** shows the
  clock's tempo. The clock's tempo is not saved as a setting: back on CLOCK INT, the FM-1's own BPM is used again.
  If the clock drops out for a moment (under 2 s), the sequencer waits and goes on with the song when it comes back.
  A clock that comes in is never passed on; with CLOCK INT Frodhes sends its own ([MIDI out](#12-midi)).
The tempo also drives the arpeggiator and the sequencer. The tempo you set by hand (TAP or BPM) is kept when you
switch off; the one a MIDI clock sets is not, and a clock never causes a save.

## 9. Scales

On the SCALE page, **SNAP** lets every key play but moves out-of-scale notes onto the scale, and **DEGREE** turns the
white keys into the scale's steps (C plays the root) so you can play any scale with white keys only. Both act on
the FM-1's keys; notes from USB-MIDI play as sent (except as the root of a DIATONIC chord).
While a scale is on, the keys that play its root glow dimly (in DEGREE: the C keys), so you can always find the
keynote.

## 10. Sustain and polyphony

**REC** is the sustain pedal. **Hold** it like a pedal, or **tap** it to latch the sustain on, and tap again to
release. The header shows **SUS** while it holds. Over MIDI, CC 64 works with half-pedalling: with the dampers
only touching, the key-up knock and the felt's sound are softer too, in step with how lightly they damp. Letting a MIDI pedal
up (CC 64 below 64) also releases a latched REC, so a real pedal always works as a pedal; with no CC 64 coming in,
the latch stays on until you tap REC again.

**Polyphony: 14 voices** on every instrument, counting notes still ringing under the sustain and the notes that
chord mode, the arpeggiator and the sequencer play. Striking a note that is still sounding reuses its voice, so
repeated notes do not use up voices (after a change to the voice settings the ringing note fades out first, as below,
and the new strike takes the new settings: [VOICE](#voice-13-and-23)). One note more takes over the quietest released
note first, or else the oldest held one, with a short fade (2.2 ms on the electric pianos, one 5.8 ms block on VIBES
and MARIMBA), so there is no click. On every instrument, more than 5 notes at the same
instant (a chord of 6 or more from a computer, a sequencer step) start 5 at a time, 2.9 ms apart, in order. The audio also has a safety guard: if it ever ran late, the quietest released note
would be faded out rather than letting the sound break up. In testing, with every voice struck and every effect on,
the guard never acts.

## 11. Sound and volume tips

- **KEY VEL** ([VOICE 3/3](#voice-33-velocity)) sets the velocity of a medium press (with TOUCH FIXED, of every press). 96–108 is a
  good start; the bark comes in above about 100. If you play softly and the sound stays thin, try TOUCH **LIGHT**
  (SETUP); if your normal playing already barks, **HEAVY**.
- **MASTER is digital.** For the least hiss on the headphone jack, keep MASTER high and turn your speakers or
  headphones down instead. Between notes the output is exact silence, so the jack is silent too.
- **TYPE** changes the whole instrument: try BELL DYNO for glassy ballads and SUITCASE for the classic vibrato with
  the tremolo on PAN.
- Every effect is set to keep about the same volume when you switch it on, and none adds peak level: switched on,
  an effect keeps the sound's loudest moments within 2 dB of the dry sound's (the deep phaser settings are quieter
  instead; an EQ boost or a resonant filter peak you dial in is yours). The compressor's MAKEUP and each preset's LEVEL (SETUP) let you fine-tune it.

## 12. MIDI

Frodhes is a class-compliant USB-MIDI device and also listens to the FM-1's **TRS MIDI input** (3.5 mm; MIDI page:
TRS IN, CHANNEL). Notes play with their velocity, even in loudness: velocity 1 the softest, 127 the loudest, each
step the same step in loudness on every TYPE ([velocity page](#voice-33-velocity)), and go through the arpeggiator
when it runs; the FM-1's keys also send their
notes to the computer.

**MIDI out** goes over USB (the FM-1's TRS jack is MIDI in only; the SMK-37 sends the same out of its TRS jack too,
[SMK37.md](SMK37.md#what-differs-from-the-fm-1)), everything on CHANNEL (channel 1 when ALL):

- **Notes:** the keys, chord mode, the arpeggiator and the sequencer. Notes that come in over MIDI are not sent back,
  but what the arpeggiator or the sequencer makes from them is, so switch MIDI thru off in your computer's software.
- **Controls:** every knob, card, button, pad and fader you move that has a CC in the table below sends that CC, with
  the value that sets the same when it is sent back in, so a recording of them plays the panel back as you moved it.
  That includes the FX button (CC 111), REC as the sustain (CC 64), PLAY on the SEQUENCER page (CC 60), the
  sequencer's CLEAR and UNDO (CC 43 / 44), the arpeggiator's and chord mode's cards, and the TYPE (CC 80 for the
  electric pianos, CC 79 for VIBES and MARIMBA). Over USB a fast turn sends every step; the TRS jack, which is
  slower, skips steps when it must and always sends the last one.
- **Not sent:** anything that came in over MIDI (no echo), a preset change (loaded, NEXT, undone or by program change:
  no CCs and no program change), and the answers to the developer CCs.
- **The SMK-37's wheels:** the pitch wheel as pitch bend (back at rest: exactly the centre), the mod wheel as CC 1.
- **MIDI clock:** with **CLOCK INT** (the MIDI page), 24 pulses a beat at the tempo, and **Start** / **Stop** when
  the sequencer starts and stops (so a drum machine or a computer can follow it). With **CLOCK EXT** no clock goes
  out: a clock that comes in is never passed on.

**Program Change** 0–15 loads F01–F16, 16–31 loads U01–U16, and 32–38 loads F17–F23.

**Pitch bend** (the pitch wheel, USB or TRS, on CHANNEL) bends every TYPE ±2 semitones: every note that sounds
glides with the wheel and a note struck while the wheel is moved starts at the bent pitch; every sounding note moves
together, so a full chord stays in tune with itself while you bend. The bend stays across a preset change and adds to
TUNE. A note keeps the TUNE it was struck with: turning TUNE retunes the next notes, and the wheel never changes the
notes already sounding by more than the bend. CC 121 (reset all controllers) and pulling the USB cable put it back to 0. On VIBES and
MARIMBA every bar and tube moves together and keeps ringing as it bends (from 0.9.17); the bend reaches them about
6 ms after the electric pianos.

**Release velocity** (the note-off velocity, from a keyboard that sends it) shapes how the electric piano's damper lands: a
quick lift (127) damps faster and harder, with a slightly louder knock (NOISE); a slow lift (1) lets the felt settle
gently and the note ring on a little longer. 64, or no release velocity (a note-off at 0, a note-on at velocity 0),
is the normal release. The FM-1's own keys have no release speed: they always release normally. VIBES and MARIMBA
ignore it. (The damper's own settle follows the register: a little slower in the bass, quicker in the
treble.)

**SPREAD** (CC 105, saved with the preset; MIDI only, there is no card for it) spreads the electric piano across the stereo
field by key, low keys left, high keys right, as seen from the player. 0 (the default) is the piano with a little room
width (below); 64 a gentle
width; 127 places the lowest key of an 88-key piano fully left and the highest fully right. It is set at each strike
(turning it moves the next notes). The chorus, phaser, delay and reverb take the spread; COMP, DRIVE, the FILTER and
TREM/WAH work on the mono sum, and SPREAD follows their level (a hard drive narrows the image a little). VIBES and
MARIMBA ignore it.

**Width.** With SPREAD at 0 every sound gets one side-wall reflection: the mid and upper range (about 570 Hz to 4 kHz)
10 ms late, about 14 dB down, on the side only (left plus, right minus). The bass stays centred, nothing is modulated,
and the mono sum is unchanged, so a mono speaker hears exactly the piano. On headphones the piano is no longer a point
in the middle; the loudness and the chord peaks stay the same. It applies with the effects on and off (after them, so
the FILTER, TREM and the delay reach it too), and it fades out while SPREAD is above 0, which brings its own side.

| CC | Parameter | CC | Parameter |
| --- | --- | --- | --- |
| 79 | TYPE of the bar instruments: 0–95 VIBES, 96–127 MARIMBA | 80 | TYPE of the electric pianos (0–25 STAGE, 26–51 SUITCASE, 52–76 FELT, 77–102 DYNO, 103–127 WHURLI) |
| 28–31 | TONE / BARK / BELL / HAMMER | 102 / 103 / 104 | DECAY / RELEASE (VIBES: DAMPER; MARIMBA: MUTE) / NOISE |
| 47 / 48 | VIBES MOTOR on (≥ 64) / DEPTH (no effect on MARIMBA) | 49 / 50 / 51 | VIBES MOTOR SPEED / SHAPE / SYNC |
| 105 | SPREAD: the electric piano across the stereo field by key (0 mono, the default; saved with the preset) | 64 | Sustain (half-pedal) |
| Pitch bend | ±2 semitones, every TYPE | 121 | Reset all controllers: the pitch bend back to 0 |
| 120 / 123 | All notes off: every note held over MIDI is let go and rings out through the dampers (MARIMBA: stopped by the hand), every tail ending within 8 s (keys still held on the FM-1, the arpeggiator's HOLD and the sequencer keep going) | | |
| 106 / 107 | COMP on (≥ 64; with THRESHOLD at 0 it starts at −16 dB with the make-up, as the panel) / THRESHOLD (0 to −40 dB; switch it on with 106) | 112 / 113 | COMP RATIO / MAKEUP |
| 108 / 109 | COMP ATTACK / RELEASE | | |
| 34 / 35 | EQ LOW / MID (−15 to +15 dB, 64 = 0 dB) | 36 / 37 | EQ MID FREQ (200 Hz – 5 kHz) / HIGH |
| 81 | DRIVE (AMOUNT) | 82 / 83 | DRIVE TONE / MIX |
| 84 | DRIVE type: 0–63 OFF, 64–75 KHLON, 76–87 TSH8, 88–99 OHCD, 100–111 BHLUE, 112–127 FDRV (WARM in the desktop plugin) | | |
| 70 / 74 | FILTER TYPE (7 bands: off, LP12, LP18, HP12, HP18, BP, notch) / CUTOFF | 71 / 72 | FILTER RESONANCE / LFO AMOUNT |
| 75 / 76 | LFO SHAPE (6 bands) / RATE | 77 / 78 | LFO SYNC / RETRIG (free, key) |
| 17 | TREM/WAH: 0–42 off, 43–85 trem/pan, 86–127 wah | 18 / 19 | TREM DEPTH / RATE |
| 20 / 21 / 22 | TREM SYNC / MODE (0–63 pan, 64–127 am) / SHAPE | 85 | Chorus / phaser switch: 0–42 both off, 43–85 chorus, 86–127 phaser |
| 12 / 13 / 14 | PHASER on / DEPTH / SPEED | 15 / 16 | PHASER SYNC / FEEDBACK |
| 86 / 87 | CHORUS DEPTH / SPEED (the phaser's, when only the phaser is on) | 23 | CHORUS SYNC |
| 88 / 89 / 90 | DELAY type (0–31 off, 32–63 DIG, 64–95 ANA, 96–127 TAPE) / MIX / TIME | 25 / 26 / 27 | DELAY SYNC / FEEDBACK / TONE |
| 95 | REVERB type: 0–31 OFF, 32–63 HALL, 64–95 PLATE, 96–127 INFINITE | 91 | REVERB (MIX) |
| 92 / 93 / 94 | REVERB DECAY / TONE / PRE-DELAY (0–80 ms) | 73 | REVERB SIZE (0 = AUTO: from MIX, on INFINITE 5.0) |
| 68 / 69 | REVERB MOD (64 = the default) / LOW CUT (0 = off, 20–800 Hz) | | |
| 52 / 53 | ARP MODE (0 off, 1 up, 2 down, 3 up-dn, 4 order, 5 random) / RATE (0–5: 1/4 … 1/32) | 54 / 55 | ARP OCTAVES (0–3 = 1–4) / GATE (10–100 %) |
| 56 / 57 | CHORD TYPE (0–14 as listed) / INVERSION (0–3) | 58 / 59 | CHORD VOICING (0–2) / STRUM (0–12 × 5 ms) |
| 60 / 61 | SEQUENCER play (≥ 64) or stop (< 64) / BARS (1–16) | 62 / 63 | SEQUENCER QUANT (0–5) / recording (≥ 64) |
| 43 / 44 | SEQUENCER CLEAR / UNDO (≥ 64) | 45 / 46 | SEQUENCER ERASE (≥ 64 on) / SWING (50–75) |
| 110 | LEVEL (64 = 0 dB) | 111 | All effects but the compressor off (≥ 64) / on |
| 114 | USB VOL: knob (< 64) / fixed | 40 | RESPONSE: 0–63 FULL, 64–127 LIGHT (the velocity response, every TYPE) |

**For developers and testing.** These CCs are for test tools, not for playing; [BUILD.md](BUILD.md#developer-midi-ccs) says
what each one does.

| CC | What it is |
| --- | --- |
| 2 / 3 / 11 | The screen's colour candidate, a colour test pattern and the cards' design, for comparing on the FM-1 (not saved) |
| 4 / 8 | Battery query / a simulated battery reading |
| 9 | The bar instruments' mode cap (not saved) |
| 10 | Reset every LFO, the delay and reverb lines and the noise to their start state, for comparing recordings |
| 24 | Reserved: accepted and saved, no effect yet |
| 41 / 42 | Key velocity's test mode and counters (not saved) |
| 116 | CPU load and USB audio health query |
| 117 / 118 | Extra work added to the first / second core, to find the two-core load limit (fault-test builds only; the released images ignore them) |
| 119 | Raw voice: every effect and the limiter bypassed (≥ 64) |

On the Move the same CCs reach Frodhes through Schwung's track, except the sequencer's and the chords'
(43–46, 56–63), which do nothing there ([MOVE.md](MOVE.md), "MIDI and tempo").

The desktop plugin (CLAP, VST3 and AU), the MPC and the Move ignore CCs 2–4, 8–11, 41, 42, 114, 116 and 119:
they belong to the FM-1 and its test tools.

On the computer the FM-1 is called **Frodhes FM-1** (an SMK-37 running Frodhes: **Frodhes SMK-37 Pro**, Frodhes
SMK-37 Elite or Frodhes MKE-P37): its MIDI port, its audio input and the USB device list all carry that name. During
an install it shows up under another name for a moment; that is normal. After an update from an older Frodhes, a DAW
may list it as a new device: switch the Frodhes FM-1 port on once in its MIDI preferences. A Mac may keep the old
entry in Audio MIDI Setup, greyed out; nothing needs deleting.

**USB audio:** class-compliant stereo, 16-bit, 44.1 or 48 kHz. It records exactly what Frodhes plays, digitally,
without the headphone jack's hiss. It does not play audio from the computer. Saving the settings while you record
does not disturb the recording (section 6, "What is kept, and when"). The USB audio comes a few milliseconds later
than the jack; a DAW's latency compensation takes care of it when you record. It works with phones and tablets as
well as computers: every USB packet has its nominal size, and the stream follows the host's clock, so hosts that click on
an uneven stream record it cleanly.

### A keyboard on the USB port (USB host)

The FM-1's USB port can be the host of a USB-MIDI keyboard or controller, so you can play Frodhes from it with no
computer in between (the FM-1 only). Turn **USB HOST** on the [SETUP](#setup) page **ON**, or hold **OCT−** and
**OCT+** together for a second (the octave stays as it was): the footer says **USB HOST**. Then unplug the
computer and plug the keyboard in.

**The FM-1 has one USB port, and it is either the keyboard's host or the computer's device, never both.** While it
hosts there is no USB audio and no USB MIDI to a computer, phone or tablet. To play a USB keyboard *and* send the
sound to a computer, phone or tablet, leave the FM-1 as **USB COMPUTER** and plug the keyboard into that computer,
phone or tablet instead (through a hub or adapter if needed), then route the keyboard's MIDI to Frodhes in your music
app; or play the FM-1 from a keyboard with a MIDI out on the TRS input.

Connecting the keyboard:

- **A keyboard or piano with its own power plug:** straight in, with a USB-C to USB-B cable (most digital pianos)
  or a USB-C OTG adapter to USB-A.
- **A controller powered over USB:** through a **powered USB hub** or a **powered OTG adapter** (one that takes its
  own power). The FM-1 gives the port no 5 V, so a controller plugged straight in stays dark.

When it connects the footer shows its name. Notes (with velocity), the sustain pedal, pitch bend, the controllers in
the [CC table](#12-midi) and the clock reach Frodhes as they would from a computer, filtered by CHANNEL; what Frodhes
sends to USB-MIDI (the keys, chord mode, the arpeggiator, the sequencer) goes to the device instead, so a sound
module or a synth on the port plays along. Other messages: **NOT MIDI** (not a USB-MIDI device, or it did not
answer), **NOT SUPPORTED** (a low-speed device), **UNPLUGGED** (the notes, the pedal and the pitch bend it held are
let go).

While it hosts there is no USB audio, no MIDI to a computer and no update over USB: the headphone jack and the TRS
input work as always, and the keys and the TRS input keep playing while a device connects. Turn USB HOST **OFF**,
or hold OCT− and OCT+ again for a second, to give the port back to the computer (the footer says
**USB COMPUTER**); it reconnects within a second. The choice is never saved: switching the FM-1 off and on always
starts it as **USB COMPUTER**, the computer's USB device, so updates and the USB rescue work as always. One device at
a time, directly or behind one hub; SysEx is not passed either way.

## 13. If something goes wrong

- **No sound:** check MASTER, that FX has not bypassed a sound you relied on (BYP in the header), LEVEL on SETUP,
  and on the MIDI page that CHANNEL is ALL or the channel your keyboard sends on.
- **Keys play odd notes or keep playing:** chord mode (CHORD page), the arpeggiator with HOLD (ARPEGGIO) or the
  sequencer may be on; the EDIT, ARP and SEQ lights show it.
- **The sound is thin or quiet:** raise KEY VEL, or try TOUCH **LIGHT** or RESPONSE **LIGHT** ([VOICE 3/3](#voice-33-velocity)).
- **A crash** shows FRODHES CRASH and three numbers for 8 s, then the FM-1 restarts. Please report all three.
- **The footer shows FX CORE OFF: RESTART:** the FM-1's second processor, the one that runs the effects, has
  stopped. Frodhes plays on without the effects, with up to 10 voices, so the sound never breaks up. Switch the FM-1
  off and on to get the effects back. If you see it again, please report what you were playing.
- **At power-on** Frodhes comes back as you left it, on the PERFORM page: the sound, octave, tempo, scale, chord mode,
  arpeggiator (HOLD too) and MIDI settings, with the effects on and the sustain off. So if keys play chords or an
  arpeggio right away, check the CHORD and ARPEGGIO pages.
  The setup and your user presets are kept together in two places in the flash and a save writes the older one, so
  if the power goes while it is being saved (a fraction of a second, about 2 s after a change or at a SAVE), only that
  last change is lost, never the setup or a preset. The pattern has one place: a power cut while it is saved loses
  the pattern only.
- **It does not start:** switch the FM-1 off, hold **OCT−** and switch it on. That is the USB rescue: install again
  ([section 1](#install)). Your FM-1 can always be recovered this way.
- **The computer, phone or tablet does not see the FM-1 (no USB audio or MIDI):** check that the footer does not say
  **USB HOST**; turn USB HOST **OFF** (SETUP), hold OCT− and OCT+ for a second, or switch the FM-1 off and on
  ([USB host](#a-keyboard-on-the-usb-port-usb-host)). On a phone or tablet, also check that its system is up to date
  (one report: an older system did not see the FM-1, the current one does).
- **A USB keyboard is not found (USB host):** it needs power of its own or a powered hub (the FM-1 gives the port no
  5 V); after **NOT MIDI** unplug it and plug it in again to retry. Back to the computer: USB HOST **OFF**
  (SETUP), hold OCT− and OCT+ for a second, or switch the FM-1 off and on.
- **It shows UPDATE MODE or UPDATE FAILED at power-on:** an install was cut off; install again ([section 1](#install)).
- **Back to the original firmware:** see [Going back to the original firmware](#going-back-to-the-original-firmware).

## 14. Specifications

| | |
| --- | --- |
| **Sound** | A physical model computed live, no samples. Electric pianos: hammer, tine, tonebar and pickup, every key a little different, the tine's slow whirl on E2–C6, SPREAD across the stereo field (CC 105); 4 types (STAGE 77, SUITCASE, EARLY FELT, BELL DYNO). VIBES: a vibraphone, mallet, bar modes, tuned tube and motor. MARIMBA: rosewood bars, mallet, bar modes and tuned tube, no damper or motor (C2–C7 authentic) |
| **Polyphony** | 14 voices (the electric pianos, VIBES and MARIMBA); a 15th note takes over the quietest released note (else the oldest held one) with a short fade (2.2 ms on the electric pianos, 5.8 ms on VIBES and MARIMBA) |
| **Range** | 88 notes, A0–C8 over MIDI (notes outside play the nearest end); the 27 keys play F3–G5, OCT ±2 octaves, TRANSP ±24 semitones, TUNE ±50 cents |
| **Velocity** | MIDI 1–127. The FM-1's keys: F3–C5 sense how firmly they land (TOUCH LIGHT / MEDIUM / HEAVY, KEY VEL the velocity of a medium press, default 96), C#5–G5 play the recent average; TOUCH FIXED: every key at KEY VEL (1–127). MIDI notes in: even in loudness, 1 the softest to 127 the loudest, every TYPE |
| **Audio** | 44.1 kHz, integer processing, 256-frame blocks (5.8 ms) played in two halves of 2.9 ms (a note starts at the next half), the voices on one core and the effects on the other; output limiter; silent between notes (no hiss on the USB audio) |
| **Latency** | From a MIDI note (USB) to the headphone jack: about 6.5 ms (9 in 10 notes within 8 ms, the slowest 8.5 ms). To the USB audio, including the computer's buffers: about 10.5 ms |
| **Outputs** | Stereo headphone jack (MASTER); USB audio to the computer, stereo 16-bit, 44.1 or 48 kHz, following MASTER or fixed (USB VOL) |
| **MIDI in** | USB-MIDI and the TRS jack (on / off); CHANNEL ALL or 1–16 |
| **MIDI out** | USB (the SMK-37: its TRS jack too): notes from the keys, chord mode, arpeggiator and sequencer; the CC of every control moved; the SMK-37's wheels (pitch bend, CC 1); with CLOCK INT the clock and Start / Stop. No program change out |
| **Clock** | CLOCK INT or EXT: 24 PPQN in from USB or TRS, 40–240 BPM; the synced effects, the arpeggiator and the sequencer locked to its pulses; Start plays from bar 1, Continue from where Stop left it, Stop stops |
| **Tempo** | 40–240 BPM; tap tempo on PLAY |
| **Presets** | 23 factory (F01–F23) + 16 user (U01–U16); Program Change 0–15 (F01–F16), 16–31 (U01–U16), 32–38 (F17–F23) |
| **Effects** | COMP → EQ → DRIVE → FILTER → TREM/WAH → PHASER → CHORUS → DELAY → REVERB → limiter |
| Compressor | Threshold 0 to −40 dB, ratio 1.5:1–20:1, attack 0.1–50 ms, release 20 ms–1.5 s (CC 109), makeup 0 to +24 dB |
| EQ | LOW shelf 120 Hz, MID bell (Q 0.9) 200 Hz–5 kHz, HIGH shelf 5 kHz; each ±15 dB; CC 34–37 |
| Filter | LP12, LP18, HP12, HP18, BP, NOTCH; 30 Hz–16 kHz; resonance Q 0.7–20; LFO ±4 octaves |
| LFO | SINE, TRI, SAW, RAMP, SQR, S&H; 0.01–12 Hz or synced; FREE or KEY retrigger |
| Tremolo / wah | PAN, TREM (SHAPE: sine to square, then an amp tremolo), WAH (the wah keeps the level); 0.5–12 Hz or synced. VIBES: its own motor, 0.5–10 Hz |
| Phaser / chorus | Stereo phaser with feedback, stereo chorus; 0.25–6 Hz or synced |
| Delay | DIG, ANA or TAPE (a tape echo); 20 ms–1.48 s or synced; FEEDBK independent of MIX, ANA and TAPE self-oscillating from FEEDBK ≈ 115 |
| **Scales** | 11 scales, any root; OFF / SNAP / DEGREE |
| **Chords** | 15 chord types, inversions, CLOSE / OPEN / +BASS voicing, strum 0–60 ms |
| **Sequencer** | 1–16 bars of 4/4, up to 448 notes; QUANT OFF, 1/4, 1/8, 1/16, 1/8T, 1/16T; SWING 50–75 %; overdub and step recording |
| **Arpeggiator** | UP, DOWN, UP-DN, ORDER, RANDOM; 1/4–1/32; 1–4 octaves; gate 10–100 %; HOLD; up to 16 notes |
| **Sustain** | REC (hold, or tap to latch) and CC 64 with half-pedalling |
| **Recovery** | Hold OCT− while switching on: the USB rescue. No factory reset |

## 15. Appendix: the SMK-37

Frodhes also builds for the SMK-37 (SMK-37 Pro, SMK-37 Elite, MKE-P37), the same chip as the FM-1, from the same
source: one package per model on the [release page](https://github.com/leonardoMirabal/frodhes/releases/latest).
Everything in this manual applies to the
sound and the pages; the SMK-37 reaches them with its own buttons, its eight knobs (K5..K8 are the four cards), its
pads, faders and wheels. Its manual has the files, the flash backup to make first, the install, the way back to stock,
the controls and what differs: **[SMK37.md](SMK37.md)**.

![The FRODHES page on the SMK-37: the cards on K5..K8](manual/img/smk/smk-frodhes.png?v=857f5b7f)

## 16. Appendix: the Ableton Move

Frodhes also runs on the Move, a standalone groove box, as a sound generator of Schwung, the community module host
on it: the same instruments and effects as on the FM-1, in their higher-quality version, with 16 voices on every instrument and
the reverb at the full sample rate. It
installs and updates through Schwung Manager. Everything in this manual applies to the sound; Frodhes draws its own
screen on the Move, the eight knobs as eight cards a page at a time. Its manual has the install, the screen, every
page and what differs: **[MOVE.md](MOVE.md)**.

![Frodhes' screen on the Move: the DRIVE/FILTER page, eight knobs as eight cards](manual/img/move/move-drive-filter.png?v=18fa53cf)

## 17. Appendix: the desktop plugin

Frodhes also runs in your music software as an instrument plugin: CLAP and VST3 on macOS, Windows and Linux, and an
Audio Unit on macOS. It has the same instruments, effects and factory sounds as the FM-1, computed by the same code,
in the higher-quality version, with 24 voices. Everything in this manual applies to the sound, except that the
DRIVE's first type is **WARM**, the plugin's own drive, in place of FDRV ([DRIVE](#drive)). Its own window shows the pages as cards
with knobs, with the presets, MIDI learn, the effects' bypass, the sustain latch and five octaves of keys (E1 to E6;
OCT − and OCT + move them by an octave); a click on an effect's lamp, on
its tab, switches that effect on or off. Keys, tabs and the two switches look pressed while you hold the mouse button
on them. With the effects bypassed, the effects' knobs, OFF | ON switches and menus dim (they still answer); in
SETTINGS the BPM row is disabled while the tempo comes from your host or a MIDI clock. Your host saves everything with the project. The host's tempo drives the
synced effects; the FM-1's sequencer, arpeggiator and chord mode are not in
the plugin. When a newer Frodhes is out, the plugin downloads its package into Downloads and shows an INSTALL key on
the window that opens it; close your music software, then install (it asks GitHub at most once a day; SETTINGS >
UPDATES OFF turns it off:
[PLUGIN.md](PLUGIN.md#check-for-updates)). The downloads, the install and the first-open steps for a plugin that is
not signed yet: [the README](../README.md#on-your-computer-the-desktop-plugin).

![The desktop plugin's window: the VOICE knobs, two effect sections and a keyboard](manual/img/plugin/plugin-main.png?v=ef26fd84)

## 18. Appendix: the Akai MPC

Frodhes also runs on Akai MPC standalone hardware as a plugin (MPC OS 3.10.1 or later, External Plugin Support on):
the desktop plugin's engine in the higher-quality version, 16 voices on every instrument, and the factory presets
F01-F61 as its programs. Everything in this manual applies to the sound. Its pages on the MPC's screen show the
plugin's look: eight pages of large knobs in panels of four, each panel one Q-Link group; touching a panel brings it
under the Q-Links. The MPC's tempo drives the synced effects; the FM-1's sequencer, arpeggiator and chord mode are not
in the plugin. The download, the install (by hand, or from the Open MPC catalogue with its Plugin Manager) and the page list:
[docs/MPC.md](MPC.md).

![Frodhes on the Akai MPC: the VOICE page](manual/img/mpc/mpc-voice.png?v=ab028bbc)

---

Frodhes is free software under the GPL-3.0 licence, built on [Dinghy](https://github.com/zvenson/dinghy),
[Felucca](https://github.com/hugelton/Felucca) and [SLOOP](https://github.com/isod89/sloop-fm1). MIDI pitch bend is
genkigenki's work; key velocity on the FM-1's keys follows Charles Vestal's
[fm1-velocity](https://github.com/charlesvestal/fm1-velocity). Source and issues:
[github.com/leonardoMirabal/frodhes](https://github.com/leonardoMirabal/frodhes).
