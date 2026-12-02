set(NES_DIR "${CMAKE_CURRENT_LIST_DIR}/nes")
file(GLOB NES_MAPPERS "${NES_DIR}/mappers/*.c")
file(GLOB NES_AUDIO "${NES_DIR}/sndhrdw/*.c")
add_library(radiomaster_nes STATIC
  ${NES_DIR}/nes_session.c
  ${NES_DIR}/cpu/nes6502.c
  ${NES_DIR}/nes/nes.c
  ${NES_DIR}/nes/nes_ppu.c
  ${NES_DIR}/nes/nes_mmc.c
  ${NES_DIR}/nes/nesinput.c
  ${NES_DIR}/nes/nes_pal.c
  ${NES_DIR}/nes/mmclist.c
  ${NES_DIR}/bitmap.c
  ${NES_MAPPERS}
  ${NES_AUDIO}
)
target_include_directories(radiomaster_nes PRIVATE ${NES_DIR})
target_compile_options(radiomaster_nes PRIVATE -O3 -Wno-error)
target_link_libraries(firmware PRIVATE radiomaster_nes)
