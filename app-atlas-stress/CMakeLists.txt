########################################################################################################################
# atlas-stress: the penguin26-stress-v2 Atlas stress harness, built for the mhs-script shmoo
# (scripts/shmoo/run-atlas-stress.sh). Output: build/atlas-stress.elf.
#
# Sources are from penguin26-stress-v2/src/atlas-stress (kit v2, Nov 12). Build settings follow the kit's
# atlas-stress.elf: GCC 13.2.0, -O2, rv64gcv_zfh, per-function sections with --gc-sections, full newlib
# (nosys.specs, not nano), a 4 KiB stack, the kit's stress.ld (stress_cfg block at 0x0800EFE0), and
# -Wl,--wrap=main so __wrap_main (wrap_main.c) sets up UART0 before main.
########################################################################################################################

add_executable(atlas-stress
  atlas_stress.c
  exit.c
  wrap_main.c
  runtime/atlas_host.c
)

target_include_directories(atlas-stress PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/runtime
)

target_compile_options(atlas-stress PRIVATE
  -march=rv64gcv_zfh -mabi=lp64d -O2 -ffunction-sections -fdata-sections
)

# Drop the directory-wide "-T platform/penguin/penguin.ld" (a second -T would duplicate every
# output section) and link with the kit's stress.ld instead.
set_property(TARGET atlas-stress PROPERTY LINK_OPTIONS "")
target_link_options(atlas-stress PRIVATE
  -static -nostartfiles
  -march=rv64gcv_zfh -mabi=lp64d -mcmodel=medany -specs=nosys.specs
  -T ${CMAKE_CURRENT_SOURCE_DIR}/stress.ld
  -Wl,--defsym=__stack_size=0x1000
  -Wl,--wrap=main
  -Wl,--gc-sections
)
set_property(TARGET atlas-stress APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/stress.ld)

target_link_libraries(atlas-stress PRIVATE
  -L${CMAKE_BINARY_DIR}/glossy -Wl,--whole-archive glossy -Wl,--no-whole-archive
)

set_target_properties(atlas-stress PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
