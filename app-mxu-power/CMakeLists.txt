########################################################################################################################
# mxu-power: mhs-script shmoo copies of the prebuilt Atlas MXU power images from Nicolas Reed's kit
# (penguin26-atlas-mxu-power-dataflow-2026-12-04): silicon/mxu0-ws.elf and silicon/mxu1-ws.elf, the highest MXU0 and
# MXU1 matmul rates, plus silicon/idle.elf (Atlas held halted for the same duration: the baseline to subtract).
# The kit has no sources, so these are not rebuilt: shmoo_power_elf.py copies each pinned image,
# rewrites its verdict strings to mhs-script's markers and adds the `seconds` symbol run.sh needs (see that script).
#
#   cmake --build build --target mxu-power      ->  build/mxu0-ws.elf, build/mxu1-ws.elf, build/idle.elf
#   scripts/shmoo/run-mxu0-ws.sh / run-mxu1-ws.sh / run-idle.sh go in the GUI's "DUT run script" field.
#
# Each image runs a fixed ~12.0e9 cycles (120 s at 100 MHz), so the GUI's test duration must cover 12.0e9 / clock;
# the run scripts refuse a shorter one.
########################################################################################################################

set(MXU_POWER_KIT /bwrcq/scratch/reednicolas/penguin26-atlas-mxu-power-dataflow-2026-12-04
    CACHE PATH "Extracted penguin26-atlas-mxu-power-dataflow kit (read only)")
find_program(PYTHON3 python3 REQUIRED)

# SHA-256 pins from the kit's AGENTS.md archive inventory.
set(MXU_POWER_mxu0-ws_SHA256 c9fdf6da18c4f9d635b223dd8a50e426990b1289d7460f430458d48738c306c0)
set(MXU_POWER_mxu1-ws_SHA256 b3144cee301d4f5839d17683147a55e40db5b3fcce14c3a78223423df4197695)
set(MXU_POWER_idle_SHA256 eb22726c24e0b4cb86263c750698bb295fc12e5dff0ccab6932131261a011f29)

set(MXU_POWER_OUTPUTS)
foreach(variant mxu0-ws mxu1-ws idle)
  set(in ${MXU_POWER_KIT}/silicon/${variant}.elf)
  set(out ${CMAKE_BINARY_DIR}/${variant}.elf)
  add_custom_command(
    OUTPUT ${out}
    COMMAND ${PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/shmoo_power_elf.py
            --sha256 ${MXU_POWER_${variant}_SHA256} ${in} ${out}
    DEPENDS ${in} ${CMAKE_CURRENT_SOURCE_DIR}/shmoo_power_elf.py
    COMMENT "mhs-script copy of ${variant}.elf from the MXU power kit"
    VERBATIM)
  list(APPEND MXU_POWER_OUTPUTS ${out})
endforeach()

# Not part of `all`: it needs the kit on shared scratch.
add_custom_target(mxu-power DEPENDS ${MXU_POWER_OUTPUTS})
