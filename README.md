# estima-eva-dash

NERV-style engine dashboard for a 2002 Toyota Estima (ACR30W).

Status: design stage. No hardware bought yet.

## Plan (24 Nov 2026)
- Screen and brain in one: a 5-inch 800x480 ESP32-S3 display board, programmed over USB-C, UI drawn with LVGL.
- Car data: WiFi ELM327 v1.5 adapter (PIC18F25K80 chip). The board joins the adapter's network in code at start-up. The car speaks Toyota K-line, not generic OBD-II, so the adapter gets a custom init. Test the adapter on the car with a phone app before buying anything else.
- Sound: small speaker on the board's speaker output; clips read from the SD card `sounds/` folder.
- Power: ignition-switched 12 V socket.
- Case: 3D printed, to be designed once the board is chosen.

## Layout
- `ui/` browser mock-ups of the screens at 800x480, using only shapes LVGL can draw.
- `docs/` research notes.
- `sounds/` put your own audio clips here. Nothing copyrighted is kept in this repo.

## Credits and limits
Look inspired by the MIT-licensed [idrive7-EVAHUD](https://github.com/PenguinDukeYDAuto/idrive7-EVAHUD). No NERV logo, anime artwork, anime audio or commercial fonts are included, and none should be committed.
