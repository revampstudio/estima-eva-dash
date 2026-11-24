# Sound slots

Empty on purpose. The dashboard knows **when** each sound plays; the clips are yours to add.
Drop a file with the slot's name in this folder and it is used; leave a slot empty and it stays silent.
Audio files in this folder are ignored by git, so nothing here is ever committed.

| Slot | File | Plays | When | Suggested length |
|---|---|---|---|---|
| boot | `sounds/boot.wav` | once | Power-on, as the start-up self-check begins | about 2 s |
| confirm | `sounds/confirm.wav` | once | Self-check passed; and when a caution or alarm clears back to normal | about 0.5 s |
| speed_chime | `sounds/speed_chime.wav` | repeats | Speed chime (105 km/h or more), for as long as it owns the screen | about 1 s per repeat, with its own pause at the end |
| caution | `sounds/caution.wav` | once | A caution starts: coolant caution, charging fault, low battery, cold engine over-rev, intake air hot, throttle sensor, O2 sensor, fuel trim lean or rich | about 1 s |
| warning | `sounds/warning.wav` | once | An alarm that sounds once starts: over-voltage, misfire code | about 1.5 s |
| alarm | `sounds/alarm.wav` | repeats | Coolant alarm or over-rev, for as long as it owns the screen | about 1 s per repeat |
| check_engine | `sounds/check_engine.wav` | once | Each stored fault code not seen before | about 1.5 s |
| link_lost | `sounds/link_lost.wav` | once | The OBD adapter has been silent for 3 s | about 1 s |
| link_restored | `sounds/link_restored.wav` | once | First reply after the link was lost | about 0.7 s |

The list lives in one place in the code, `firmware/logic/sound.h` (`SOUND_SLOT_TABLE`). Which rule uses
which slot follows from the sound column of the rule table in `firmware/logic/warn_config.h`:
rules marked "no sound" (sensor fault, pending codes, engine cold, long idle) have no slot.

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
- Web simulator (`ui/simulator-web.html`): shows the slot name when it fires. "Load your own files" lets you
  pick files named by slot (`caution.wav`, `alarm.mp3`, ...); they play in the browser and are not uploaded or stored.
- Device: copy this folder to the SD card as `sounds/`. Not built yet; the board's speaker output is not chosen,
  so the format above is the plan, not a tested fact.
- The demo video has no sound track.

Do not add anime audio or other copyrighted clips to the repository.
