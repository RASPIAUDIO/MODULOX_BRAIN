set(probe_linker_fragments "")
if(FELUCCA_SOURCE)
    set(native "${CMAKE_CURRENT_LIST_DIR}/../native")
    set(felucca_unit "${CMAKE_CURRENT_BINARY_DIR}/felucca_modulox.c")
    if(NOT EXISTS "${FELUCCA_SOURCE}/build/gen/felucca_tables.h")
        message(FATAL_ERROR "Generate the Felucca assets using the upstream platforms/gen.sh")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${native}/prepare.py" "${FELUCCA_SOURCE}/platforms/m5stack/main/felucca_m5.c")
    execute_process(COMMAND "${PYTHON}" "${native}/prepare.py" "${FELUCCA_SOURCE}" "${felucca_unit}"
                    COMMAND_ERROR_IS_FATAL ANY)
    set(probe_sources "${felucca_unit}" "${native}/board.cpp" "../../main/audio_output.cpp")
    if(FELUCCA_WEB_PANEL)
        list(APPEND probe_sources "${native}/panel_usb.cpp")
    endif()
    set(probe_linker_fragments "${native}/linker.lf")
elseif(FM1_LINK_PROBE)
    set(probe_sources "link.cpp" "lcd_link.cpp" "midi_link.cpp" "../../main/audio_output.cpp")
else()
    set(probe_sources "probe.cpp")
endif()
idf_component_register(
    SRCS ${probe_sources} "../../main/display.cpp" "../../main/runtime_diagnostics.cpp"
    INCLUDE_DIRS "../../main" "${CMAKE_BINARY_DIR}/generated"
    LDFRAGMENTS ${probe_linker_fragments}
    PRIV_REQUIRES app_update esp_driver_gpio esp_driver_spi esp_lcd esp_psram esp_timer
                  pthread vfs esp_driver_usb_serial_jtag spi_flash mbedtls esp_driver_i2s esp_driver_i2c esp_driver_uart json
)
if(FELUCCA_SOURCE)
    if(FELUCCA_WEB_PANEL)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FELUCCA_WEB_PANEL=1)
    endif()
    set_source_files_properties("${felucca_unit}" PROPERTIES
        INCLUDE_DIRECTORIES "${native};${FELUCCA_SOURCE};${FELUCCA_SOURCE}/build/gen;${FELUCCA_SOURCE}/firmware/src;${FELUCCA_SOURCE}/firmware/hal;${FELUCCA_SOURCE}/firmware/bsp/chip;${FELUCCA_SOURCE}/firmware/bsp/boards/fm1"
        COMPILE_OPTIONS "-std=gnu99;-w;-O2;-ffp-contract=off;-DFELUCCA_VERSION=\"v1.8.3-modulox\"")
elseif(NOT FM1_LINK_PROBE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FM1_PROBE_SECONDS=${FM1_PROBE_SECONDS})
    add_prebuilt_library(fm1_probe_rust "${FM1_PROBE_ARCHIVE}" PRIV_REQUIRES pthread vfs)
    target_link_libraries(${COMPONENT_LIB} PRIVATE fm1_probe_rust)
endif()
if(FM1_LINK_SERVICE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FM1_LINK_SERVICE=1)
endif()
if(NOT FM1_MIDI_TX_GPIO STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FM1_MIDI_TX_GPIO=${FM1_MIDI_TX_GPIO})
endif()
if(FM1_MIDI_LOOPBACK_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FM1_MIDI_LOOPBACK_TEST=1)
endif()
