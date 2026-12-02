if(FM1_LINK_PROBE)
    set(probe_sources "link.cpp" "lcd_link.cpp" "midi_link.cpp" "../../main/audio_output.cpp")
else()
    set(probe_sources "probe.cpp")
endif()
idf_component_register(
    SRCS ${probe_sources} "../../main/display.cpp" "../../main/runtime_diagnostics.cpp"
    INCLUDE_DIRS "../../main" "${CMAKE_BINARY_DIR}/generated"
    PRIV_REQUIRES app_update esp_driver_gpio esp_driver_spi esp_lcd esp_psram esp_timer
                  pthread vfs esp_driver_usb_serial_jtag spi_flash mbedtls esp_driver_i2s esp_driver_i2c esp_driver_uart json
)
if(NOT FM1_LINK_PROBE)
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
