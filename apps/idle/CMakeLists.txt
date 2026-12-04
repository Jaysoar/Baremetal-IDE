#################################
# idle: shmoo baseline. Atlas stays halted and Shuttle sleeps in wfi for `seconds`
# (scripts/shmoo/run-idle.sh).
#################################

add_executable(idle
  src/main.c
)

target_include_directories(idle PUBLIC include)

target_compile_options(idle PRIVATE -O2 -std=gnu99 -fno-common -fno-builtin-printf)
target_link_options(idle PRIVATE -specs=nano.specs)

target_link_libraries(idle PRIVATE
  -L${CMAKE_BINARY_DIR}/glossy -Wl,--whole-archive glossy -Wl,--no-whole-archive
)

# build/idle.elf, where scripts/shmoo/run-idle.sh looks for it
set_target_properties(idle PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
