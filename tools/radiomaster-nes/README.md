# Radiomaster NES v0.9

Open Controls before Play. Each of the eight NES actions accepts two alternative
inputs. Either input activates the action. Select None to clear a slot. One
source may activate multiple actions. The default remains the right stick plus
1, 2, SYS and MDL. Both sticks use physical directions independent of radio mode.
Choices also include all six function buttons, seven navigation keys (including
wheel press and RTN), eight trim directions, SA–SF positions, S1/S2 low/high
and both wheel rotation directions. Power retains its system function.
Wheel movement pulses the action; switch positions hold it. S2 still adjusts
audio when assigned. Tap RTN on the full-screen display and then the header
close button to leave even with physical RTN assigned.

Assignments save to /NES/controls-v2.bin. On first use, v0.8a's four-button
file is imported if present. A game reads raw trims and function buttons;
during play trim presses do not change model trims and the six function buttons
do not toggle the model's latched states. Hardware validation of controls,
touch navigation, and migration is pending.

# Radiomaster NES v0.8a

Select a file under /NES, assign A, B, Select and Start from the four dropdowns
and tap Play. Each action can use 1–6, SYS or MDL. Selecting an occupied button
swaps the two actions. The right stick provides direction. Controls are saved
to /NES/controls.bin and shown beside the small game view.

S2 adjusts NES audio from mute to the radio's configured listening level.
During play the screen stays fully lit, model timers pause, model special
functions pause, and mixer, trainer, telemetry and stick-centre warnings are
suppressed. Leaving the game resumes the normal radio settings. Global
special functions and transmitter battery monitoring remain active.

The bounded reader accepts single-console NTSC iNES and compatible NES 2.0
files (submapper zero, linear sizes, supported RAM layout), including a 512-byte
trainer and four-screen flag. Payload limit is 1 MiB, subject to available RAM.
Registered mapper numbers (37): 0, 1, 2, 3, 4, 7, 8, 9, 10, 11, 15, 16, 18, 21, 22, 23, 25, 32, 33, 34, 41, 46, 64, 65, 66, 70, 73, 75, 78, 79, 85, 87, 93, 94, 160, 229, 231. Mapper implementations vary in
accuracy; PAL timing, FDS, battery save files and specialized controllers are
outside this build.

Native synthetic ROMs exercise boot and display output for each registered
mapper, trainer placement, basic NES 2.0 parsing, controls, PCM, scaling and
selected MMC1/MMC2/MMC3 banking. No commercial games are included. Hardware
checks still needed: timer value before/after play, throttle-triggered alerts,
brightness through the configured timeout, S2 range, saved bindings after
relaunch, actual game compatibility, RF state and sustained frame rate.

## Previous versions


v0.5 passed the native smoke test but firmware linking failed because the
full mapper registry pulled the mapper 2 console output into EdgeTX.
v0.5a links only MMC2 and initializes the PPU nametable mapping before the
first reset.

[v0.5a built successfully for TX15](https://github.com/yblessac/Radiomaster-NES/actions/runs/46776502162).
It added 32 kHz PCM mixing, the RF interlock and the emulator frame-rate display.

v0.5b reads CPU operands bytewise to handle misalignment, 6502 zero-page
wrapping and operands crossing a switchable ROM bank boundary. It adds
a CHR latch regression case to the synthetic ROM test.
[The TX15 build passed](https://github.com/yblessac/Radiomaster-NES/actions/runs/46777147117).

v0.5c also reads both TX15 module power-enable GPIO levels and corrects
an unsigned pixel fill operation for left-edge PPU clipping.

The v0.7a workflow builds the TX15 firmware and runs a native smoke test
against the same pinned Nofrendo source. Earlier workflows remain available.

Open Tools > Radiomaster NES, pick a .nes file in the /NES folder on the SD card,
and press Play.
The loader accepts NTSC iNES 1.0 cartridges for mappers 0 (NROM), 1 (MMC1)
4 (MMC3) and 9 (MMC2). MMC3 supports 32–256 KiB PRG and 8–128 KiB CHR ROM.
MMC1 is bounded to 32–256 KiB PRG and up to 128 KiB CHR.
The mapper 9 layout is 128 KiB PRG and 128 KiB CHR. CHR RAM is supported
where applicable. Provide your own ROM copy.
The page starts only when both module settings, pulse protocols and EdgeTX's
recorded module power state are off and both power-enable GPIOs read low. It stops if any of these checks fail
during gameplay. While the session is active, the pulse scheduler requests
no module protocol and the module power API rejects enable requests.
Physical RF output has to be measured on the radio.

Use the right stick for directions, physical buttons 1 and 2 for A and B,
SYS for Select and MDL for Start. The windowed view includes the controls
and a Full screen button. Press RTN to return to the windowed view.
Press RTN again to leave the game, then reopen the tool to select another ROM.
Both views scale the 256 × 224 image at its original proportions. The title
reports emulator frame rate in windowed mode and the emulator targets 60 FPS.
The APU generates signed 32 kHz PCM for the EdgeTX mixer. The bounded audio
queue is cleared on exit and the existing audio path applies speaker volume.

The native smoke test uses an original, synthetic MMC2 ROM to check PRG
and CHR switching, controller input, pixel output, pulse audio, read failures,
header rejection and repeated session cleanup. Hardware verification remains
pending for the TX15 display, SD interface, speaker, controls, frame rate
and RF state. The commercial Punch-Out!! ROM still needs a gameplay test.

v0.7 combines palette lookup and nearest-neighbour scaling before display,
avoiding LVGL's per-pixel image transformation. The scheduler can advance
two emulated frames in a single menu update, with a single display conversion.
The title reports emulator speed. Displayed FPS and speed on TX15 Max still
require measurement. Native tests cover synthetic mapper 0, 1, 4 and 9 cartridges.
