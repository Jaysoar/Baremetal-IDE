########################################################################################################################
# mxu-stress: back-to-back launches of atlas-stress's six MXU programs, for the mhs-script shmoo
# (scripts/shmoo/run-mxu-stress.sh). Output: build/mxu-stress.elf.
#
# Built exactly like atlas-stress (see app-atlas-stress/CMakeLists.txt) and from its files: the Atlas host runtime,
# stress_common.h / stress_shmoo.h, the generated programs and expected hashes, the UART0 setup (wrap_main.c), exit.c
# and stress.ld (stress_cfg block at 0x0800EFE0). Only mxu_stress.c is new.
#
# MXU_REPEATS sets the default launches per batch (also settable at run time: mww <&mxu_repeats> <n>).
########################################################################################################################

set(MXU_REPEATS 64 CACHE STRING "mxu-stress: default launches of each program per batch")
set(ATLAS_STRESS_DIR ${CMAKE_SOURCE_DIR}/app-atlas-stress)

add_executable(mxu-stress
  mxu_stress.c
  ${ATLAS_STRESS_DIR}/exit.c
  ${ATLAS_STRESS_DIR}/wrap_main.c
  ${ATLAS_STRESS_DIR}/runtime/atlas_host.c
)

target_include_directories(mxu-stress PRIVATE
  ${ATLAS_STRESS_DIR}
  ${ATLAS_STRESS_DIR}/runtime
)

target_compile_definitions(mxu-stress PRIVATE MXU_REPEATS=${MXU_REPEATS}u)

target_compile_options(mxu-stress PRIVATE
  -march=rv64gcv_zfh -mabi=lp64d -O2 -ffunction-sections -fdata-sections
)

# Same link setup as atlas-stress: drop the directory-wide "-T penguin.ld" and use stress.ld.
set_property(TARGET mxu-stress PROPERTY LINK_OPTIONS "")
target_link_options(mxu-stress PRIVATE
  -static -nostartfiles
  -march=rv64gcv_zfh -mabi=lp64d -mcmodel=medany -specs=nosys.specs
  -T ${ATLAS_STRESS_DIR}/stress.ld
  -Wl,--defsym=__stack_size=0x1000
  -Wl,--wrap=main
  -Wl,--gc-sections
)
set_property(TARGET mxu-stress APPEND PROPERTY LINK_DEPENDS ${ATLAS_STRESS_DIR}/stress.ld)

target_link_libraries(mxu-stress PRIVATE
  -L${CMAKE_BINARY_DIR}/glossy -Wl,--whole-archive glossy -Wl,--no-whole-archive
)

set_target_properties(mxu-stress PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
