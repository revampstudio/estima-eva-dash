# Sound slots

The dashboard knows **when** each sound plays; this folder holds **what** plays.
A file with the slot's name is used; a missing slot stays silent. Replace any file to change that sound.

All nine are generic alarm and UI tones synthesised from plain waveforms by `tools/gen_tones.py`
(no recordings, no third-party audio). Only the nine slot files are committed; any other file you
drop here stays local.

| Slot | Current tone | Length |
|---|---|---|
| boot | power sweep: rising saw sweep into a chime | 2.0 s |
| confirm | square click: hard 2.5 kHz digital click | 0.5 s |
| caution | whoop: rising 500 to 1500 Hz square sweep | 1.0 s |
| warning | master warning: cockpit-style triple chime | 1.5 s |
| alarm | klaxon: harsh detuned honk with a pause | 1.0 s |
| check_engine | pulse buzz: low 440 Hz buzz, five pulses | 1.0 s |
| link_lost | triple beep: beep-beep-beep, pause | 1.0 s |
| link_restored | up three: three rising notes | 0.7 s |
| high_rev | shift blip: two quick rising square blips (a placeholder, added 7 Dec 2026 and not picked by ear) | 0.4 s |

Picked by ear on 25 Nov 2026. `python3 tools/gen_tones.py out/` regenerates the 46 candidates
(needs numpy); the file names there are `<group>__<name>.wav`, and the picks above are
`alarm__klaxon`, `warning__master_warning`, `alarm__whoop`, `alarm__pulse_buzz`,
`alarm__triple_beep`, `link_restored__up_three`, `confirm__square_click`, `boot__power_sweep`,
`high_rev__shift_blip` (the other two high-rev candidates are `high_rev__rev_zip` and `high_rev__ping`).

| Slot | File | Plays | When | Suggested length |
|---|---|---|---|---|
| boot | `sounds/boot.wav` | once | Power-on, as the start-up self-check begins | about 2 s |
| confirm | `sounds/confirm.wav` | once | Self-check passed with nothing wrong; and when the last caution, alarm or stored code is gone | about 0.5 s |
| caution | `sounds/caution.wav` | once | A caution takes the screen: coolant caution, charging fault, low battery, cold engine over-rev, intake air hot, throttle sensor, O2 sensor, fuel trim lean or rich | about 1 s |
| warning | `sounds/warning.wav` | once | An alarm that sounds once takes the screen: over-voltage, misfire code | about 1.5 s |
| alarm | `sounds/alarm.wav` | repeats | Coolant alarm or over-rev, for as long as it owns the screen | about 1 s per repeat |
| check_engine | `sounds/check_engine.wav` | once | The fault-code page appears; and each new stored code while it is up | about 1.5 s |
| link_lost | `sounds/link_lost.wav` | once | The link-lost screen appears (adapter silent for 3 s) | about 1 s |
| link_restored | `sounds/link_restored.wav` | once | First reply after the link was lost | about 0.7 s |
| high_rev | `sounds/high_rev.wav` | once | The revs rise through 4000 r/min; again only after they have dropped below 3700. Not while over-rev or cold engine over-rev is on, the link is lost, or another warning sound is playing | under 1 s |

"Takes the screen" is meant literally: a sound belongs to what the driver sees. It plays when its state's
screen appears, the first time and again if that screen comes back after more than 5 s away; a fault that is
true underneath a more urgent screen is silent until its own screen shows. Sounds due together play one after
the other, the most urgent first; one that would start more than 2 s late is dropped.

The list lives in one place in the code, `firmware/logic/sound.h` (`SOUND_SLOT_TABLE`). Which rule uses
which slot follows from the sound column of the rule table in `firmware/logic/warn_config.h`:
rules marked "no sound" (sensor fault, fault codes stored, pending codes, engine cold, long idle) have no slot.
`high_rev` belongs to no rule in that table: it is a cue, not a state (`WARN_HIGH_REV_ON_RPM` and
`WARN_HIGH_REV_REARM_RPM` in the same file), and it plays at once or not at all.

## File format

16-bit PCM, mono, 22 050 Hz, WAV (`.wav`).

- WAV is uncompressed, so the ESP32-S3 can send it straight to its speaker amplifier with no decoder.
- Mono because there is one small speaker.
- 22 050 Hz carries everything up to 11 kHz, plenty for chimes and alarm tones, at half the data of CD rate.
  One second is 44 kB.

To convert any clip: `ffmpeg -i in.mp3 -ac 1 -ar 22050 -c:a pcm_s16le sounds/caution.wav`

Repeating slots are played end to end with no gap added: put the pause you want at the end of the clip.

## Where the files are used

- Mac simulator (`./run-sim.sh`): plays `sounds/<slot>.wav` if it exists, converting other WAV formats itself.
  The terminal prints every sound as it fires and says once which files are missing.
- Web simulator (`ui/simulator-web.html`): `./build-web.sh` puts the nine files inside the page, so it has sound
  with nothing else to copy; rebuild after changing a file. It shows the slot name when it fires. The file picker
  lets you try other files named by slot (`caution.wav`, `alarm.mp3`, ...); they play in the browser and are not
  uploaded or stored. A browser may stay silent until the page has been clicked or tapped once.
- Demo video (`./run-sim.sh --record demo`): the sound track is these files, played by the same sound logic and
  the same two-voice mixer as the Mac simulator, on the recording's own clock.
- Board: `./board/build.sh` links the nine files into the firmware image (no SD card); `board/main/audio.c` plays
  them through the I2S amplifier. A file that is not 16-bit mono 22 050 Hz PCM is left out with a line in the
  board's log, and that sound stays silent. Rebuild and flash again after changing a file. Not yet heard on the
  real board.

All players behave the same way: one voice for one-shot sounds (a new one cuts off the one still playing)
and one for the repeating sound; when both sound at once they are added and limited to full scale.

Do not add anime audio or other copyrighted clips to the repository.
