# Radiomaster NES v0.5c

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

The v0.5c workflow builds the TX15 firmware and runs a native smoke test
against the same pinned Nofrendo source. Earlier workflows remain available.

The Tools > Radiomaster NES page reads `/NES/PunchOut.nes` from the SD card.
The loader accepts NTSC iNES mapper 9 cartridges with 128 KiB PRG and
128 KiB CHR and no trainer or four-screen flag. Provide your own ROM copy.
The page starts only when both module settings, pulse protocols and EdgeTX's
recorded module power state are off and both power-enable GPIOs read low. It stops if any of these checks fail
during gameplay. While the session is active, the pulse scheduler requests
no module protocol and the module power API rejects enable requests.
Physical RF output has to be measured on the radio.

Use the right stick for directions. Move the left stick right for A and
left for B. Use MDL for Start and TELE for Select. Exit via the header back button or
long-press RTN. The page targets 60 emulated frames per second with a
256 × 224 RGB565 canvas. The title reports the measured emulator frame rate.
The APU generates signed 32 kHz PCM for the EdgeTX mixer. The bounded audio
queue is cleared on exit and the existing audio path applies speaker volume.

The native smoke test uses an original, synthetic MMC2 ROM to check PRG
and CHR switching, controller input, pixel output, pulse audio, read failures,
header rejection and repeated session cleanup. Hardware verification remains
pending for the TX15 display, SD interface, speaker, controls, frame rate
and RF state. The commercial Punch-Out!! ROM still needs a gameplay test.
