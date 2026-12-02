# Radiomaster NES v0.5

The v0.5 workflow builds the TX15 firmware and runs a native smoke test
against the same pinned Nofrendo source. Earlier workflows remain available.

The Tools > Radiomaster NES page reads `/NES/PunchOut.nes` from the SD card.
The loader accepts NTSC iNES mapper 9 cartridges with 128 KiB PRG and
128 KiB CHR and no trainer or four-screen flag. No game ROM is included.
The page starts only when both module settings, pulse protocols and EdgeTX's
recorded module power state are off. It stops if any of these checks fail
during gameplay. The page never enables either RF module. Physical RF output
has to be measured on the radio.

Use the right stick for directions, the left stick horizontally for A/B,
MDL for Start and TELE for Select. Exit via the header back button or
long-press RTN. The page targets 60 emulated frames per second with a
256 × 224 RGB565 canvas. APU samples are generated and discarded.

The native smoke test uses an original, synthetic MMC2 ROM to check PRG
switching, controller input, pixel output, read failures, header rejection
and repeated session cleanup. That test does not exercise the TX15 display,
SD interface or physical controls, or the commercial Punch-Out!! ROM.
Observed radio frame rate and RF output are pending hardware tests.
