import shutil
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
radio = Path("radio/src")
port = radio / "radiomaster_nes"
engine = port / "nes"
shutil.copytree(Path(sys.argv[1]) / "nes", engine)

for name, old, new in (
    ("log.h", '#include "edx_xprintf.h"', ""),
    ("osd.h", '#include "hw_config.h"', "#include <stdint.h>"),
    ("vid_drv.h", "#include \"bitmap.h\"", '#include <stdint.h>\n#include "bitmap.h"'),
):
    path = engine / name
    original = path.read_text()
    assert original.count(old) == 1, name
    path.write_text(original.replace(old, new))

core = engine / "nes/nes.c"
source = core.read_text().replace('#include "../nofrendo.h"\n', "")
start = source.index("static void system_video(")
end = source.index("static void mem_trash(", start)
source = source[:start] + """void nes_step_frame(void)
{
   nes_renderframe(true);
}

""" + source[end:]
start = source.index('   gui_sendmsg(GUI_GREEN, "NES %s",')
end = source.index(";", start) + 1
source = source[:start] + """   nes.scanline_cycles = 0;
   nes.fiq_cycles = (int)NES_FIQ_PERIOD;""" + source[end:]
core.write_text(source)

# Once eight joypad bits have been read the hardware shifts out ones.
inputs = engine / "nes/nesinput.c"
source = inputs.read_text()
for pad in (0, 1):
    anchor = f"   return (0x40 | ((value >> pad{pad}_readcount++) & 1));"
    assert source.count(anchor) == 1
    source = source.replace(anchor, f"   if (pad{pad}_readcount >= 8) return 0x41;\n{anchor}")
inputs.write_text(source)

# Read CPU words bytewise so that unaligned operands are valid on ARM
# and operands spanning a bank boundary use the next mapped bank.
cpu = engine / "cpu/nes6502.c"
source = cpu.read_text()
start = source.index("#ifdef HOST_LITTLE_ENDIAN")
end = source.index("INLINE void bank_writebyte", start)
cpu.write_text(source[:start] + """INLINE uint32 zp_readword(uint8 address)
{
   return ram[address] | ((uint32)ram[(uint8)(address + 1)] << 8);
}

INLINE uint8 bank_readbyte(uint32 address)
{
   address &= 0xFFFF;
   if (address < 0x2000)
      return ram[address & 0x7FF];
   return cpu.mem_page[address >> NES6502_BANKSHIFT][address & NES6502_BANKMASK];
}

INLINE uint32 bank_readword(uint32 address)
{
   return bank_readbyte(address) | ((uint32)bank_readbyte(address + 1) << 8);
}

""" + source[end:])

# Link the mappers supported by the bounded reader. Do not link the public
# registry's other mappers, some of which depend on host console I/O.
registry = engine / "nes/mmclist.c"
source = registry.read_text()
start = source.index("extern mapintf_t map0_intf;")
end = source.index("NULL};", start) + len("NULL};")
registry.write_text(source[:start] + """extern mapintf_t map0_intf;
extern mapintf_t map1_intf;
extern mapintf_t map4_intf;
extern mapintf_t map9_intf;

mapintf_t *mappers[] = {&map0_intf, &map1_intf, &map4_intf, &map9_intf, NULL};""" + source[end:])

# The first PPU context has no nametable pages attached yet.
ppu = engine / "nes/nes_ppu.c"
source = ppu.read_text()
anchor = "   ppu = *src_ppu;\n"
assert source.count(anchor) == 1
source = source.replace(anchor, anchor + """
   if (NULL == src_ppu->page[8])
   {
      ppu_mirror(0, 0, 1, 1);
      return;
   }
""")
anchor = "      uint32 bg_clear = FULLBG | FULLBG << 8 | FULLBG << 16 | FULLBG << 24;"
assert source.count(anchor) == 1
ppu.write_text(source.replace(anchor, "      uint32 bg_clear = (uint32)FULLBG * 0x01010101u;"))

for name in ("nes_session.c", "nes_session.h"):
    shutil.copyfile(here / name, engine / name)
shutil.copyfile(here / "engine.cmake", port / "engine.cmake")

if "--host-only" not in sys.argv:
    cmake = radio / "CMakeLists.txt"
    with cmake.open("a") as out:
        out.write("\ninclude(radiomaster_nes/engine.cmake)\n")

    tools = radio / "gui/colorlcd/radio/radio_tools.cpp"
    source = tools.read_text()
    for anchor, addition in (
        ("struct ToolButton : public TextButton {", (here / "radio_page.inc").read_text() + "\n"),
        ("  customUITools(tools);", ""),
    ):
        assert source.count(anchor) == 1, anchor
        if not addition:
            anchor += "\n"
            addition = anchor + '  tools.emplace_back(ToolEntry{"Radiomaster NES", "", run_radiomaster_nes});\n'
            source = source.replace(anchor, addition)
        else:
            source = source.replace(anchor, addition + anchor)
    tools.write_text(source)

    tasks = radio / "tasks.cpp"
    source = tasks.read_text()
    anchor = "#define MENU_TASK_PERIOD"
    assert source.count(anchor) == 1
    source = source.replace(anchor, "bool radiomasterNesActive();\n\n" + anchor)
    anchor = "sleep_until(&next_tick, MENU_TASK_PERIOD);"
    assert source.count(anchor) == 1
    source = source.replace(
        anchor, "sleep_until(&next_tick, radiomasterNesActive() ? 5 : MENU_TASK_PERIOD);"
    )
    tasks.write_text(source)

    audio = radio / "audio.cpp"
    source = audio.read_text()
    anchor = "#define RIFF_CHUNK_SIZE"
    assert source.count(anchor) == 1
    source = source.replace(anchor, (here / "audio_mix.inc").read_text() + "\n" + anchor)
    anchor = "    // push the buffer if needed"
    assert source.count(anchor) == 1
    source = source.replace(anchor, """    result = mixRadiomasterNes(buffer, fade);
    if (result > 0) size = max(size, result);

""" + anchor)
    audio.write_text(source)

    for name, anchor, guard in (
        ("pulses/pulses.cpp", "uint8_t getRequiredProtocol(uint8_t module)",
         "  if (radiomasterNesActive()) return PROTOCOL_CHANNELS_NONE;"),
        ("hal/module_port.cpp", "void modulePortSetPower(uint8_t module, uint8_t enable)",
         "  if (enable && radiomasterNesActive()) return;"),
    ):
        path = radio / name
        source = path.read_text()
        anchor += "\n{"
        assert source.count(anchor) == 1, name
        source = source.replace(anchor, "bool radiomasterNesActive();\n\n" + anchor + "\n" + guard)
        path.write_text(source)
