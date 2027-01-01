# Frodhes on iPhone and iPad

Frodhes runs on iPhone and iPad as an app of its own and as an Audio Unit (AUv3) instrument inside your music app.
It is the same electric piano, vibraphone and marimba as on the FM-1 and in the desktop plugin, with the same
effects and factory sounds, computed by the same code in its higher-quality version, with 24 voices on every
instrument. Every note is computed live from a physical model of the instrument: the app holds no recordings.

This manual covers what is different on iPhone and iPad: the app, its two layouts, touch, the Audio Unit, MIDI and
presets. It also describes each instrument and effect in short.

![Frodhes on an iPhone: the VOICE page above, the keys below](manual/img/ios/iphone-pages.png?v=70ef2ef7)

## Contents

1. [What you need](#what-you-need)
2. [Getting started](#getting-started)
3. [The app's screen](#the-apps-screen)
4. [SETUP](#setup)
5. [Frodhes as an Audio Unit](#frodhes-as-an-audio-unit)
6. [The two layouts](#the-two-layouts)
7. [Touch](#touch)
8. [The pages](#the-pages)
9. [The classic window](#the-classic-window)
10. [The instruments](#the-instruments)
11. [The effects](#the-effects)
12. [Presets and saving](#presets-and-saving)
13. [MIDI and tempo](#midi-and-tempo)
14. [Several Frodhes at once](#several-frodhes-at-once)
15. [Limits](#limits)
16. [Troubleshooting](#troubleshooting)

## What you need

- An iPhone or an iPad with iOS or iPadOS 15 or later. On an iPhone the app runs in landscape only; on an iPad it
  runs in every orientation, in Split View and in Slide Over.
- For the Audio Unit: a music app that loads Audio Unit (AUv3) instruments.
- Optional: a MIDI keyboard (USB or Bluetooth MIDI) and a sustain pedal on it.

## Getting started

### Install

Install Frodhes from the App Store. The download holds both the app and the Audio Unit. Open the app once after you
install it: that lets the system list the Audio Unit for your music apps.

### Your first sound

1. Open Frodhes.
2. Touch the keys at the bottom of the screen. A new Frodhes plays **F01 TINE**, a stage electric piano.
3. Strike a key near its front edge (the bottom of the key) to play loud, near its back to play soft.

### On its own or inside a music app

- **The app** plays on its own, with its own keys, MIDI input and audio settings ([The app's
  screen](#the-apps-screen), [SETUP](#setup)).
- **The Audio Unit** plays inside your music app, on an instrument track or channel ([Frodhes as an Audio
  Unit](#frodhes-as-an-audio-unit)). Your music app then gives it MIDI, plays its sound and saves it with your
  project.

Both show the same instrument window: the pages of knobs ([The pages](#the-pages)) or the classic window ([The
classic window](#the-classic-window)).

## The app's screen

The app's screen has two parts: the instrument window above, and a keyboard strip below.

![The iPad in portrait: the classic window above, the keyboard strip below](manual/img/ios/ipad-classic.png?v=148826e5)

### The keyboard strip

| Control | What it does |
| --- | --- |
| **Chevron** (left) | Hides the keys, so that the instrument window gets the space. Touch it again to show them |
| **OCTAVE < C3 >** | Moves the keys down or up one octave. The middle box names the lowest key shown |
| **SUSTAIN** | Latches the sustain, as a pedal held down (CC 64). The lamp is lit while it holds. Touch it again to let go |
| **MIDI** | The lamp flashes when MIDI comes in. Touch it to pair a Bluetooth MIDI keyboard |
| **Gear** (right) | Opens [SETUP](#setup) |
| **The keys** | Play notes. Each finger plays its own note, so chords work. Slide a finger to the next key to play it |

- **Velocity**: where you strike a key sets how loud it plays: near the front edge is loud, near the back is soft.
  With a pencil, the pressure sets the velocity. SETUP > KEY VELOCITY > FIXED plays every note at velocity 100.
- **Lit keys**: a key lights amber while its note plays, also when the note comes from a MIDI keyboard.
- The strip shows more keys on a wider screen. It remembers its octave and whether the keys are hidden.

![The keys hidden: the instrument window takes the whole screen](manual/img/ios/iphone-keys-folded.png?v=981be554)
![Three notes from a MIDI keyboard: their keys light amber](manual/img/ios/iphone-playing.png?v=c86ff32e)

The app keeps the screen awake while it is in front.

## SETUP

Touch the gear on the keyboard strip. Touch **DONE**, or outside the panel, to close it.

![SETUP on an iPhone](manual/img/ios/iphone-setup.png?v=8554bff5)
![SETUP on an iPad: one column](manual/img/ios/ipad-setup.png?v=dfcec7c4)

| Row | What it does |
| --- | --- |
| **MIDI IN** | **BLUETOOTH** opens the system's Bluetooth MIDI pairing |
| **MIX WITH APPS** | **ON** (the default): Frodhes plays together with the sound of other apps. **OFF**: Frodhes takes the audio for itself and other apps go quiet |
| **BACKGROUND** | **ON** (the default): Frodhes keeps playing when you switch to another app or lock the screen, so a MIDI keyboard still plays it. **OFF**: the sound stops when the app leaves the front |
| **AUDIO BUFFER** | 64, 128, **256** (the default), 512 or 1024 frames. Tap it for the list, or slide sideways along it to step. A smaller buffer plays sooner after a key; a larger one is safer from dropouts. The line at the bottom shows what the system gave |
| **KEY VELOCITY** | **TOUCH** (the default): the on-screen keys play loud or soft by where you strike them. **FIXED**: every on-screen key plays at velocity 100. MIDI notes keep their own velocity either way |
| **TEMPO** | The app's tempo, 40.0 to 240.0 BPM (**120.0** by default), for the synced effects. Slide along the box to change it; slide your finger up or down away from the box for finer steps (FINE x4, x16); double tap it for 120.0. When a MIDI clock comes in (from a USB or Bluetooth MIDI device or another app), the effects follow the clock instead, and **MIDI CLOCK** with its tempo shows under the row's name. See [MIDI and tempo](#midi-and-tempo) |
| **LAYOUT** | **PAGES** (the pages of large knobs) or **CLASSIC** (the classic window). See [The two layouts](#the-two-layouts) |
| **ABOUT** | **NOTICES** shows the licences |

The line at the bottom shows how many MIDI sources the app hears, the audio (the sample rate, the buffer and its time
in ms) and the version.

![TEMPO held: the value large, FINE x4](manual/img/ios/setup-tempo.png?v=2b2a9fee)
![AUDIO BUFFER: its list](manual/img/ios/setup-buffer-list.png?v=ca997b46)

The audio hardware decides the final buffer. With some USB audio interfaces the system keeps a larger buffer than
the one you choose. The bottom line of SETUP always shows the real one.

## Frodhes as an Audio Unit

### Load it

Your music app lists Audio Unit instruments in its own way. In general:

1. Make an instrument track or channel, or add an instrument to one.
2. Choose the Audio Unit (AUv3) instruments, then **Frodhes**. It is listed with the maker name Leo Mirabal.
3. Open the Audio Unit's window to see its pages. Play it from your music app's keyboard or a MIDI keyboard.

If Frodhes is not in the list, open the Frodhes app once, then close your music app fully and open it again.

### What the Audio Unit does

- **Its window** is the same as in the app, without the keyboard strip: the pages or the classic window. It fills
  the space your music app gives it: the classic window keeps its 16:10 shape, centred, at the largest size that
  fits (on a wide, short window, drag its corner taller for a bigger window). A double tap on the FRODHES wordmark switches the layout ([The two
  layouts](#the-two-layouts)).
- **Parameters**: your music app sees every control as a parameter, with the same names. It can record your moves
  and play them back as automation.
- **Presets**: your music app's preset menu lists the 61 factory presets and your own. A preset you save from that
  menu is a Frodhes user preset, and a user preset you save in the window shows in that menu
  ([Presets and saving](#presets-and-saving)).
- **The project**: your music app saves the whole sound with the project and brings it back when you open it.
- **Tempo**: when your music app gives its tempo, the synced effects follow it ([MIDI and tempo](#midi-and-tempo)).
- **Latency**: about 5.9 ms at 44.1 kHz and 6.8 ms at 48 kHz. Frodhes reports it, so your music app can line its
  sound up.

## The two layouts

The instrument window has two layouts. Both change the same sound: a knob you turn in one shows the new value in the
other.

- **PAGES**: the pages of large knobs, four to a panel. This is the default on an iPhone.
- **CLASSIC**: the classic window, the desktop plugin's window with all its sections. This is the default on an
  iPad.

To switch:

- In the app: **SETUP > LAYOUT**.
- In the app and in the Audio Unit: **double tap the FRODHES wordmark** at the top left of the window. Inside a
  music app this is the only way.

The choice holds for every Frodhes window on the device, the app's and the Audio Unit's.

![The PAGES layout on an iPad in portrait: both VOICE panels at once](manual/img/ios/ipad-pages.png?v=305166aa)
![The CLASSIC layout on an iPhone: the whole window, small](manual/img/ios/iphone-classic.png?v=ec4fb6c9)
![The PAGES layout in Slide Over: one panel at a time, the page keys shortened](manual/img/ios/ipad-slideover.png?v=8b8b09a3)

The classic window keeps its shape, so on an iPhone it is small. Use the PAGES layout on a phone.

## Touch

### The PAGES layout

| Touch | What it does |
| --- | --- |
| **Slide along a knob's card** | Changes its value, from where it is (it never jumps). A large readout shows the value while you hold it |
| **Slide your finger up or down, away from the card**, while you change it | Finer steps: **FINE x4**, then **FINE x16** further away. The readout shows which |
| **Double tap a knob** | Back to its default value |
| **Tap a knob with named values** (TYPE, SHAPE, SYNC, the reverb's TYPE ...) | Opens the list of its values. Slide along it instead to step through them |
| **Press and hold a control** (half a second) | Its MIDI learn list: **MIDI LEARN** (then move a knob on your MIDI controller), **FORGET CC**, **DEFAULT VALUE**. The list's title shows the control's CC |
| **Tap a switch** | Picks that value (OFF / ON, FULL / LIGHT, the delay's DIG / ANA / TAPE ...) |
| **Tap a menu** in a panel's header (RATIO, SYNC) | Opens the list of its values; slide along it to step |
| **Tap a page key** | Shows that key's page |
| **Tap the page key that is lit** | Shows its next page or panel; the key shows where you are (`VOICE 1 / 4`) |
| **Swipe sideways** | The next or the previous panel, when the screen shows one panel at a time |
| **The preset's arrows** | The previous or the next preset |
| **Tap the preset's name** | Opens the preset list; slide along it to step through the presets |
| **Double tap the FRODHES wordmark** | Switches to the classic window |

![A knob held, the finger moved away from it: the value large, FINE x16](manual/img/ios/knob-fine.png?v=277cffb9)
![A control held: its MIDI learn list](manual/img/ios/learn-list.png?v=2e85e64a)

Every control is at least 44 points and every text at least 13 points, on every screen.

**In a list**, tap a value to choose it; the list closes. When the list has more than one page, the arrows at its
bottom turn the pages. Tap outside the list to close it without a change.

![A list: the delay's SYNC values](manual/img/ios/list-menu.png?v=25754189)

### The classic window

The classic window takes one finger at a time.

| Touch | What it does |
| --- | --- |
| **Drag a knob up or down** | Changes its value |
| **Double tap a knob** | Back to its default value |
| **Double tap a knob's value** | A field to type the value: the on-screen keyboard shows. **Return** enters it; putting the keyboard away enters it too |
| **Press and hold a knob** (half a second, the finger still) | Its menu, as a right click on the desktop: **LEARN** (then move a knob on your MIDI controller), **FORGET**, **DEFAULT** |
| **Two-finger drag up or down** | Turns the knob, switch or menu under your fingers a step at a time; on the preset list, turns its pages |
| **Tap** a switch, a menu, a tab or a button | As on the desktop: a menu opens its list, a tab shows its section |
| **Tap an effect's lamp** on its tab | Switches that effect on or off |
| **The keys** at the bottom of the window | Play one note at a time, each at velocity 100 (MIDI notes keep their own velocity). The keyboard strip of the app plays chords |
| **OCT −** / **OCT +** beside the keys | Move the window's keys down or up an octave |

## The pages

The PAGES layout shows six page keys at the top of the window: **VOICE**, **COMP EQ**, **FILTER**, **MOD**, **DELAY**
and **REVERB**. VOICE and COMP EQ have two pages each; tap the lit key again for the next one. Each page has two
panels of four controls.

On a large screen both panels of a page show at once. On a smaller one, one panel shows at a time: swipe sideways
or tap the lit key again for the next panel. The rail at the top shows the page's name and where you are in the
key's pages and panels (`VOICE 1 / 4`).

| Key | Page | First panel | Second panel |
| --- | --- | --- | --- |
| VOICE | VOICE | How the note is struck: TONE / STRIKE, BARK / MALLET, BELL / TUBE, HAMMER / WEIGHT | How notes die away: DECAY / RING, RELEASE / DAMPER, NOISE, TUNE |
| VOICE | PLAY | INSTRUMENT: TYPE, RESPONSE, SPREAD, LEVEL | PLAY: PRESET, SUSTAIN, EFFECTS BYPASS |
| COMP EQ | COMP EQ | COMP (OFF / ON, RATIO): THRESHOLD, ATTACK, RELEASE, MAKE-UP | EQ: LOW, MID, MID FREQ, HIGH |
| COMP EQ | DRIVE | DRIVE: TYPE, AMOUNT, TONE, MIX | MOTOR, for VIBES (OFF / ON): DEPTH, SPEED, SHAPE, SYNC |
| FILTER | FILTER | FILTER: TYPE, FREQ, RESO, LFO AMOUNT | FILTER LFO: SHAPE, RATE, SYNC, TRIGGER |
| MOD | MOD | TREM/WAH (OFF / TRM / WAH, PAN / AM): DEPTH, RATE, SHAPE, SYNC | PHASER (OFF / ON): DEPTH, SPEED, FEEDBACK, SYNC |
| DELAY | DELAY | CHORUS (OFF / ON): DEPTH, SPEED, FEEDBACK, SYNC | DELAY (OFF / DIG / ANA / TAPE, SYNC): MIX, TIME, FEEDBACK, TONE |
| REVERB | REVERB | REVERB: TYPE, MIX, DECAY, TONE | The room: PRE-DELAY, SIZE, MODULATION, LOW CUT |

The VOICE knobs have two names: the first is the electric piano's, the second the vibraphone's and the marimba's
(TONE on an electric piano is STRIKE on VIBES). A lamp in a panel's header is lit while that effect is on; while it
is off, the panel's values and chosen switches dim (they still work).

![VOICE](manual/img/ios/page-voice.png?v=abe073a4)
![PLAY: the instrument, the preset, SUSTAIN and EFFECTS BYPASS](manual/img/ios/page-play.png?v=5aa9e317)
![COMP EQ](manual/img/ios/page-comp-eq.png?v=7bd01fa2)
![DRIVE and the vibraphone's MOTOR](manual/img/ios/page-drive.png?v=18eaf2f6)
![FILTER and its LFO](manual/img/ios/page-filter.png?v=5c1a7489)
![MOD: tremolo or wah, and the phaser](manual/img/ios/page-mod.png?v=9d3aa082)
![DELAY: the chorus and the delay](manual/img/ios/page-delay.png?v=ad8a74c4)
![REVERB and the room](manual/img/ios/page-reverb.png?v=becea961)

(The page pictures show an iPad in landscape with every control at its default.)

The PAGES layout has no SAVE, UNDO or settings. Use the classic window for those.

## The classic window

The classic window is the desktop plugin's window, the same on every screen size (it keeps its 16:10 shape).

- **The top rail**: the FRODHES wordmark, the gear (SETTINGS), the preset's arrows and name (the name opens the
  preset list), **SAVE**, **UNDO**, the output meter and **LEVEL**.
- **VOICE**: the instrument's eight knobs, with TYPE in its header (the arrows step through the instruments).
- **Two effect panels**: COMP, EQ and DRIVE on the left (and MOTOR on VIBES), FILTER, TREM/WAH, PHASER, CHORUS,
  DELAY and REVERB on the right. Tap a tab to show that effect; tap its lamp to switch it on or off.
- **SUSTAIN** latches the sustain. **EFFECTS** bypasses every effect but the compressor, to compare the bare
  instrument with your sound.
- **The keys** play one note at a time, from E1 to E6. **OCT −** and **OCT +** beside them move the keys down or up
  an octave (the lowest key from E-1 to E4); the lowest key's name shows between them. The octave is kept with the
  app, and with your project in an Audio Unit.

**SETTINGS** (the gear) holds:

| Setting | What it does |
| --- | --- |
| MIDI CHANNEL | ALL (the default) or 1-16 |
| VELOCITY | How MIDI velocity is read: MEDIUM (as played), LIGHT, HEAVY, or FIXED (with FIXED VEL) |
| PROGRAM CHG | Program changes load presets, or are ignored |
| TEMPO SOURCE | HOST (your music app's tempo; in the app, SETUP > TEMPO or a MIDI clock), INTERNAL (the BPM setting) or MIDI CLOCK |
| BPM | The tempo for INTERNAL |
| SYNC ALL FX | Sets every tempo effect's SYNC to one note value, also when a preset loads |
| CC MAP | The MIDI controllers Frodhes answers; FORGET LEARNED clears learned controllers |

The settings belong to that Frodhes: the app keeps them, and an Audio Unit keeps them with your project. The UPDATES
row reads OFF: the App Store updates the app.

## The instruments

**TYPE** (on PLAY, or in the classic window's VOICE header) picks the instrument. A new TYPE plays from the next
note.

| TYPE | The sound |
| --- | --- |
| **TINE** | The classic stage electric piano: a tine struck by a hammer, a pickup, bark when you play hard |
| **SUITCASE** | Clean and round, with no bark, through its own amp and speaker cabinet: warm lows, a soft treble |
| **EARLY FELT** | Early felt hammers: rounder and darker |
| **BELL TINE** | A bell-like voicing: glassy |
| **REED** | A reed electric piano: a thin, hollow note played softly, a growl played hard. Keys A1 to C7 |
| **VIBES** | The vibraphone, with its motor (the DRIVE page's MOTOR panel) |
| **MARIMBA** | The marimba: wooden bars over tubes |

The VOICE controls:

| Control | Electric pianos | VIBES and MARIMBA |
| --- | --- | --- |
| TONE / STRIKE | Where the tine sits against the pickup: lower is rounder, higher has more bell and midrange | Where the mallet strikes the bar |
| BARK / MALLET | How close the pickup is: more growl on hard notes, more output | How hard the mallet is |
| BELL / TUBE | The bright metallic overtone at the start of each note | How much the tube under the bar sounds |
| HAMMER / WEIGHT | Hammer hardness: softer is darker, harder is brighter | How heavy the mallet is |
| DECAY / RING | How long a held note rings | How long a bar rings |
| RELEASE / DAMPER | How fast the damper stops a note when you let go | How fast a released bar stops |
| NOISE | The instrument's mechanical sounds: the damper, the pedal, the hammer | The same |
| TUNE | Fine tuning, ±50 cents | The same |

**RESPONSE** sets how the instrument answers velocity. **FULL** (the default) gives the full dynamic range: soft
notes are very soft. **LIGHT** lifts soft and medium notes, for a light touch. The tone is the same in both: only
the level changes. **SPREAD** spreads the keys across the stereo field. **LEVEL** is the output level.

A note that already rings keeps the sound it was struck with. Strike it again and the new strike takes the new
settings.

## The effects

The effects run in this order: **compressor, EQ, drive, filter, tremolo or wah, phaser, chorus, delay, reverb**,
then a limiter that keeps big chords from clipping. Each knob glides, so you can turn it while you play.

- **COMP**: the compressor. THRESHOLD sets where it starts (lower compresses more), RATIO how strongly (1.5:1 to
  20:1), ATTACK how fast it grabs a note, RELEASE how fast it lets go, MAKE-UP a trim on top. Every factory preset
  has it on, set for glue rather than squash.
- **EQ**: LOW (a shelf at 120 Hz), MID (a bell at MID FREQ, 200 Hz to 5 kHz) and HIGH (a shelf at 5 kHz), each ±15
  dB. At +0.0 on all three the EQ leaves the sound as it is. It sits before the drive, so it shapes what the drive
  hears.
- **DRIVE**: an overdrive. TYPE is OFF, **WARM**, **KHLON**, **TSH8**, **OHCD** or **BHLUE**: WARM is a warm,
  smooth drive; the other four follow classic overdrive circuit types. AMOUNT goes from clean to full, TONE is the
  type's tone control, MIX blends the clean and the driven sound.
- **MOTOR** (VIBES): the vibraphone's rotating discs. DEPTH, SPEED, SHAPE and SYNC (to the tempo).
- **FILTER**: TYPE is OFF, LP12, LP18 (low-pass), HP12, HP18 (high-pass), BP (band-pass) or NOTCH. FREQ is the
  cutoff (30 Hz to 16 kHz), RESO the resonance, LFO AMOUNT how far the FILTER LFO moves the cutoff. The default is
  LP18 fully open, which leaves the sound as it is: turn FREQ down to close it.
- **FILTER LFO**: SHAPE (SINE, TRI, SAW, RAMP, SQR, S&H), RATE, SYNC (FREE or a note value) and TRIGGER (FREE, or
  KEY: it starts again with every note).
- **TREM/WAH**: OFF, TRM or WAH. With TRM, **PAN** moves the sound between the sides (the suitcase piano's stereo
  vibrato) and **AM** is a volume tremolo. WAH is a touch wah: harder playing opens it. DEPTH, RATE, SHAPE, SYNC.
- **PHASER**: DEPTH, SPEED, FEEDBACK and SYNC.
- **CHORUS**: DEPTH, SPEED, FEEDBACK and SYNC. It makes the sound wider but not louder, and leaves the bass alone.
- **DELAY**: OFF, **DIG** (clean digital), **ANA** (darker, with a little wow and flutter) or **TAPE** (a tape echo
  with warm, saturating repeats). MIX goes from dry to echoes only, TIME sets the echo time (a note value when SYNC
  is set), FEEDBACK how many echoes, TONE how dark they are. On ANA and TAPE the top of FEEDBACK lets the echoes
  build up on their own: turn it down to stop them.
- **REVERB**: TYPE is OFF, **HALL**, **PLATE** or **INFINITE** (very long, slowly moving tails). MIX goes from dry
  to reverb only, DECAY sets the tail's length, TONE its brightness. On INFINITE, DECAY at its top holds the tail:
  SUSTAIN piles up what you play, FREEZE holds the tail as it is. **The room**: PRE-DELAY (a gap before the reverb,
  0-80 ms), SIZE (AUTO lets MIX set it), MODULATION (a slow drift in the tail) and LOW CUT (takes the bass out of
  what goes into the reverb).

**EFFECTS BYPASS** (on PLAY; EFFECTS in the classic window) switches every effect off at once and back on, without
changing a setting. The compressor stays on, so the level does not jump. The vibraphone's motor is part of the
instrument and stays on too.

## Presets and saving

There are 61 factory presets and your own user presets.

- **F01-F19**: the FM-1's factory sounds. F01-F04 are the four electric piano types as they are, F13 and F14 are
  VIBES, F15 and F16 MARIMBA; the others add effects.
- **F20-F57**: two more versions of each of F01-F19 (for example F20 TINE ECHO and F21 TINE TAPE).
- **F58-F61**: REED, REED GROWL, REED TREM and REED SOFT, the reed piano.
- **Your presets** come after them.

![The preset list: 61 factory presets over four pages](manual/img/ios/list-presets.png?v=2bd88e01)

**To load a preset**: tap the arrows beside the preset's name, or tap the name for the list and tap a preset. In the
Audio Unit your music app's preset menu loads them too, and so does a MIDI program change.

**To save a sound** (the classic window):

1. Touch **SAVE**. The preset box turns into a name field with the playing preset's name.
2. Type a name if you want another one: the on-screen keyboard shows while the name field is open.
3. Touch **SAVE** again. The sound is saved as a user preset under that name. If a user preset of that name exists,
   the field shows REPLACE and it is overwritten.

A factory sound saved under its own name becomes a user preset of that name. In the Audio Unit you can also save
from your music app's preset menu, under any name you type there. **UNDO** goes back to the sound you had before the
last preset load.

**Where they are kept**: each user preset is a file in a folder that the app and the Audio Unit share. A preset saved
in the app shows in the Audio Unit in every music app on the device, and the other way round.

**Your sound between sessions**: the app saves the sound and its settings when you leave it and every 15 seconds,
and brings them back when you open it again. The Audio Unit's sound is saved with your music app's project.

## MIDI and tempo

**MIDI into the app.** The app listens to every MIDI source at once: a USB keyboard, a Bluetooth MIDI keyboard
once paired (the MIDI key on the strip or SETUP > BLUETOOTH), network MIDI, and other apps. It also offers a MIDI
input named **Frodhes** that other apps can send to. A new source is found when you plug it in. In the Audio Unit,
your music app sends the MIDI.

What Frodhes answers, in the app and in the Audio Unit:

- Notes with their velocity, and the sustain pedal (CC 64, with half pedalling).
- Pitch bend: ±2 semitones on the electric pianos.
- Program change: 0-15 load F01-F16, 16-31 your first 16 user presets, 32-76 F17-F61 (the preset number plus 15).
  PROGRAM CHG in SETTINGS can turn this off.
- The FM-1's controller map: each control has its CC (the classic window's SETTINGS > CC MAP lists them).
- MIDI CHANNEL in SETTINGS picks the channel (ALL by default).

**Tempo.** The synced effects (the delay, the tremolo, the phaser, the chorus, the motor and the filter's LFO) follow
the tempo source in SETTINGS. With HOST (the default), the Audio Unit follows your music app's tempo, and the app
follows its own tempo: SETUP > TEMPO, or a MIDI clock while one comes in from any MIDI source (SETUP then shows MIDI
CLOCK and its tempo). INTERNAL uses the BPM in SETTINGS instead.

## Several Frodhes at once

You can load Frodhes on several tracks of your music app. Each one is its own instrument, with its own sound and
window. Up to 16 play at once in one music app; a 17th stays silent. Each open window uses memory, so close the
windows you do not need.

## Limits

- **No samples.** Every sound is computed as you play. The app needs no network and collects no data.
- **24 voices** on every instrument. A 25th note takes over the oldest voice, with a short fade.
- **The classic window** takes one finger at a time, so its own keys play one note at a time. Use the keyboard strip
  or a MIDI keyboard for chords.
- **Not in this version**: the FM-1's sequencer, arpeggiator, chords and scales.
- **Sample rate**: Frodhes computes at 44.1 kHz and converts to the rate of your audio. The app asks for 44.1 kHz.

## Troubleshooting

- **No sound in the app**: check the volume (Frodhes plays with the ring / silent switch on silent too). Open SETUP
  and look at its bottom line: NO AUDIO OUTPUT means the system gave the app no audio; close the app fully and open
  it again. With MIX WITH APPS ON, another app's sound plays over Frodhes; set it to OFF to hear Frodhes alone.
- **No sound in the background**: set SETUP > BACKGROUND to ON.
- **Frodhes is not in my music app's list**: open the Frodhes app once, then close the music app fully and open it
  again. Look under Audio Unit (AUv3) instruments, not effects.
- **A 17th Frodhes is silent**: 16 play at once in one music app.
- **The keys play only one note at a time**: you are playing the classic window's keys. Use the keyboard strip
  below it, or a MIDI keyboard.
- **The MIDI keyboard does nothing**: look at the MIDI lamp on the strip. If it does not flash, check the cable or
  pair the keyboard (MIDI, or SETUP > BLUETOOTH); SETUP > MIDI IN shows how many sources the app hears. If it
  flashes, check MIDI CHANNEL in the classic window's SETTINGS.
- **Every MIDI note plays at the same loudness**: VELOCITY in SETTINGS is on FIXED.
- **Crackles or dropouts**: choose a larger AUDIO BUFFER in SETUP (or in your music app), or turn some effects off.
- **The synced echoes are not in time in the app**: set SETUP > TEMPO, or send a MIDI clock. TEMPO SOURCE in
  SETTINGS must be HOST (the default).
- **The reverb holds and does not answer new notes**: REVERB TYPE is INFINITE with DECAY at FREEZE. Turn DECAY down.
- **The echoes keep building up**: the delay's FEEDBACK is near its top on ANA or TAPE. Turn it down.
- **The window is small on my iPhone**: double tap the FRODHES wordmark for the PAGES layout.
- **I cannot find SAVE**: switch to the classic window (double tap the FRODHES wordmark).

---

Frodhes is free software under the GNU General Public License, version 3 (GPL-3.0). It comes with no warranty. The
app's NOTICES (SETUP > ABOUT) list the licences of the parts it includes.
