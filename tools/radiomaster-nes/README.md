# Radiomaster NES v0.7a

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
