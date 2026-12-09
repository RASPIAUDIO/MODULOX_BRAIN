# Felucca polyphony bench on the ESP32-S31 Function-CoreBoard-1: same generated sources as the
# Modulox Brain bench, without the Brain's screen, codec and A/B updater.
cmake_minimum_required(VERSION 3.22)
set(IDF_TARGET esp32s31)
set(FELUCCA_SOURCE "" CACHE PATH "Pinned Felucca research sources")
set(FELUCCA_AUDIO_EXPERIMENT "opt" CACHE STRING "Audio variant, as in the Brain bench")
# 3519 on the Brain; bit 128 (-mno-serialize-volatile) only exists for Xtensa.
set(FELUCCA_OPT 3391 CACHE STRING "Bit mask of the opt variant's individual optimizations")
set(FELUCCA_RV 60 CACHE STRING "Bit mask of the RISC-V specific changes (see README.md)")
option(FELUCCA_S31_FM6_BENCH "Append an six-note FM6 ORGAN phase to the audio profile" OFF)
set(FELUCCA_FLAGS "" CACHE STRING "Extra compiler options for the Felucca unit, separated by semicolons")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(felucca_s31_bench)
