# Radiomaster NES v0.5a

v0.5 passed the native smoke test but firmware linking failed because the
full mapper registry pulled the mapper 2 console output into EdgeTX.
v0.5a links only MMC2 and initializes the PPU nametable mapping before the
first reset.

The v0.5a workflow builds the TX15 firmware and runs a native smoke test
against the same pinned Nofrendo source. Earlier workflows remain available.

The Tools > Radiomaster NES page reads `/NES/PunchOut.nes` from the SD card.
The loader accepts NTSC iNES mapper 9 cartridges with 128 KiB PRG and
128 KiB CHR and no trainer or four-screen flag. No game ROM is included.
The page starts only when both module settings, pulse protocols and EdgeTX's
recorded module power state are off. It stops if any of these checks fail
during gameplay. While the session is active, the pulse scheduler requests
no module protocol and the module power API rejects enable requests.
Physical RF output
has to be measured on the radio.

Use the right stick for directions, the left stick horizontally for A/B,
MDL for Start and TELE for Select. Exit via the header back button or
long-press RTN. The page targets 60 emulated frames per second with a
256 × 224 RGB565 canvas. The title reports measured emulator frames per
second. It does not report panel refresh rate.
The APU generates signed 32 kHz PCM for the EdgeTX mixer. The bounded audio
queue is cleared on exit and the existing audio path applies speaker volume.

The native smoke test uses an original, synthetic MMC2 ROM to check PRG
switching, controller input, pixel output, pulse audio, read failures, header rejection
and repeated session cleanup. That test does not exercise the TX15 display,
SD interface, speaker or physical controls, or the commercial Punch-Out!! ROM.
Observed radio frame rate and RF output are pending hardware tests.
