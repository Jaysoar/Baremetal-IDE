#################################
# vec-mx-matmul: Saturn FP8 (e4m3, e5m2) matmul shmoo test (scripts/shmoo/run.sh)
#################################

add_executable(vec-mx-matmul
  src/main.c
  src/data.S
)

target_include_directories(vec-mx-matmul PUBLIC include)

# Uses Saturn's vector extensions, and has to fit in Penguin's 64 KiB scratchpad,
# which needs newlib-nano.
target_compile_options(vec-mx-matmul PRIVATE
  -march=rv64gcv_zfh_zvfh -O2 -std=gnu99 -fno-common -fno-builtin-printf
)
target_link_options(vec-mx-matmul PRIVATE -specs=nano.specs)

target_link_libraries(vec-mx-matmul PRIVATE
  -L${CMAKE_BINARY_DIR}/glossy -Wl,--whole-archive glossy -Wl,--no-whole-archive
)

if (PROF_COV)
  target_link_libraries(vec-mx-matmul PRIVATE gcov)
endif()

# build/vec-mx-matmul.elf, where scripts/shmoo/run.sh looks for it
set_target_properties(vec-mx-matmul PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
