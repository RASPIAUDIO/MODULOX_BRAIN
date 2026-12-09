set(native "${CMAKE_CURRENT_LIST_DIR}/../../native")
set(felucca_unit "${CMAKE_CURRENT_BINARY_DIR}/felucca_modulox.c")
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    if(NOT FELUCCA_SOURCE OR NOT EXISTS "${FELUCCA_SOURCE}/build/gen/felucca_tables.h")
        message(FATAL_ERROR "Set FELUCCA_SOURCE to the pinned Felucca sources, with the upstream platforms/gen.sh assets generated")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${native}/prepare.py" "${native}/prepare_audio.py" "${FELUCCA_SOURCE}/platforms/m5stack/main/felucca_m5.c")
    math(EXPR use_signed_curve "${FELUCCA_RV} & 64")
    if(use_signed_curve AND FELUCCA_AUDIO_EXPERIMENT STREQUAL "opt")
        set(tanh_source "${FELUCCA_SOURCE}/build/gen/felucca_tables.h")
        set(tanh_generator "${CMAKE_CURRENT_LIST_DIR}/tanh_segments.py")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tanh_generator}" "${tanh_source}")
        execute_process(COMMAND "${PYTHON}" -B "${tanh_generator}" "${tanh_source}"
                        "${CMAKE_CURRENT_BINARY_DIR}/s31_tanh_segments.inc" COMMAND_ERROR_IS_FATAL ANY)
    endif()
    execute_process(COMMAND "${PYTHON}" -B "${native}/prepare.py" "${FELUCCA_SOURCE}" "${felucca_unit}" "${FELUCCA_AUDIO_EXPERIMENT}"
                    COMMAND_ERROR_IS_FATAL ANY)
endif()

idf_component_register(
    SRCS "${felucca_unit}" "board.cpp"
    INCLUDE_DIRS "${native}"
    LDFRAGMENTS "${native}/linker.lf"
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2s esp_psram esp_timer spi_flash esp_hw_support
)

# Same variant selection as ../../main/CMakeLists.txt.
target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_POLYPHONY_BENCH=1)
if(FELUCCA_S31_FM6_BENCH)
    if(NOT FELUCCA_AUDIO_EXPERIMENT)
        message(FATAL_ERROR "FM6 phase requires an audio profiling variant")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_S31_FM6_BENCH=1)
endif()
set(felucca_optimization -O2)
if(FELUCCA_AUDIO_EXPERIMENT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_AUDIO_PROFILE=1)
    set(felucca_base "${FELUCCA_AUDIO_EXPERIMENT}")
    if(FELUCCA_AUDIO_EXPERIMENT STREQUAL "opt")
        set(felucca_base fx_pipe_delay)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_OPT=${FELUCCA_OPT})
    endif()
    if(NOT felucca_base STREQUAL "profile")
        set(felucca_optimization -O3)
    endif()
    if(felucca_base MATCHES "^(dual(_ref|_early)?|fx_(split|pipe(_delay)?))$")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_DUAL_VOICES=1)
    endif()
    if(felucca_base MATCHES "^(dual_early|fx_(split|pipe(_delay)?))$")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_EARLY_VOICES=1)
    endif()
    if(felucca_base MATCHES "^fx_(split|pipe(_delay)?)$")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_FX_SPLIT=1)
    endif()
    if(felucca_base MATCHES "^fx_pipe(_delay)?$")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_FX_PIPE=1)
    endif()
    if(felucca_base STREQUAL "fx_pipe_delay")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_FX_WORKER_CHORUS_DELAY=1)
    endif()
endif()
set(felucca_flags "")
if(FELUCCA_FLAGS)
    set(felucca_flags ";${FELUCCA_FLAGS}")
endif()
set_source_files_properties("${felucca_unit}" PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR};${native};${FELUCCA_SOURCE};${FELUCCA_SOURCE}/build/gen;${FELUCCA_SOURCE}/firmware/src;${FELUCCA_SOURCE}/firmware/hal;${FELUCCA_SOURCE}/firmware/bsp/chip;${FELUCCA_SOURCE}/firmware/bsp/boards/fm1"
    COMPILE_OPTIONS "-std=gnu99;-w;${felucca_optimization};-ffp-contract=off;-DFELUCCA_VERSION=\"v1.8.3-modulox\";-DFELUCCA_RV=${FELUCCA_RV}${felucca_flags}")
