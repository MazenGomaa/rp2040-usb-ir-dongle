# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.1.1)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.1.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

# Status LED preset: zero (Waveshare RP2040-Zero), yd (VCC-GND YD-RP2040),
# pico (Raspberry Pi Pico) or none. IR pins are the same for all of them.
set(IR_BOARD "yd" CACHE STRING "Board preset for the status LEDs: zero, yd, pico, none")
set_property(CACHE IR_BOARD PROPERTY STRINGS zero yd pico none)

# SDK board: "pico" fits all of the above (2 MB+ flash, W25Q-class chip).
set(PICO_BOARD pico CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(rp2040_ir_dongle C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_executable(ir_dongle
    src/main.c
    src/dongle.c
    src/ir_io.c
    src/status_led.c
    src/tiqiaa_proto.c
    src/usb_descriptors.c
)

pico_generate_pio_header(ir_dongle ${CMAKE_CURRENT_LIST_DIR}/src/ws2812.pio)

if(IR_BOARD STREQUAL "zero")
    target_compile_definitions(ir_dongle PRIVATE BOARD_RP2040_ZERO=1)
elseif(IR_BOARD STREQUAL "yd")
    target_compile_definitions(ir_dongle PRIVATE BOARD_YD_RP2040=1)
elseif(IR_BOARD STREQUAL "pico")
    target_compile_definitions(ir_dongle PRIVATE BOARD_PICO=1)
elseif(NOT IR_BOARD STREQUAL "none")
    message(FATAL_ERROR "IR_BOARD must be zero, yd, pico or none (got '${IR_BOARD}')")
endif()
message(STATUS "Status LED preset: ${IR_BOARD}")

target_include_directories(ir_dongle PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)

# Strict warnings on this project's sources only (not the SDK).
set_source_files_properties(
    src/main.c src/dongle.c src/ir_io.c src/status_led.c src/tiqiaa_proto.c src/usb_descriptors.c
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra"
)

target_link_libraries(ir_dongle PRIVATE
    pico_stdlib
    pico_multicore
    pico_unique_id
    hardware_pwm
    hardware_pio
    tinyusb_device
)

# USB is used by the dongle itself, so debug output goes to UART0 (GP0 = TX).
pico_enable_stdio_usb(ir_dongle 0)
pico_enable_stdio_uart(ir_dongle 1)

pico_add_extra_outputs(ir_dongle)
