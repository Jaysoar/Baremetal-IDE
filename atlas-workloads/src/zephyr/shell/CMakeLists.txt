# SPDX-License-Identifier: Apache-2.0
# Minimal Zephyr shell for the penguin26 chip (scratchpad only): everything comes from Zephyr's shell subsystem.
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(scratchpad_shell)
target_sources(app PRIVATE src/main.c)
