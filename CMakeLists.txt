cmake_minimum_required(VERSION 3.13)

option(VOS_TARGET_SIM "Build SDL2 desktop simulator instead of RP2350 PicoCalc firmware" OFF)

if(VOS_TARGET_SIM)
    project(vos_sim C)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_EXTENSIONS ON)

    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED sdl2)

    add_executable(vos_sim
        src/main.c
        src/hal/sim_sdl2/hal_sim.c
        src/gui/gfx.c
        src/gui/wm.c
        src/apps/app_sysinfo.c
        src/apps/app_calc.c
        src/apps/app_mines.c
        src/apps/app_notepad.c
        src/apps/app_settings.c
    )

    target_include_directories(vos_sim PRIVATE
        src
        ${SDL2_INCLUDE_DIRS}
    )

    target_compile_definitions(vos_sim PRIVATE VOS_SIM=1)
    target_compile_options(vos_sim PRIVATE -Wall -Wextra -O2 ${SDL2_CFLAGS_OTHER})
    target_link_libraries(vos_sim PRIVATE ${SDL2_LIBRARIES} m)
else()
    # Default board: Pimoroni Pico Plus 2 W (RP2350B + 16MB Flash + 8MB PSRAM + CYW43439)
    if(NOT DEFINED PICO_BOARD)
        set(PICO_BOARD pimoroni_pico_plus2_w_rp2350 CACHE STRING "Pico board type")
    endif()

    if(NOT DEFINED PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
        set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
    endif()
    if(NOT DEFINED PICO_SDK_PATH)
        set(PICO_SDK_PATH "/home/neusse/cp_pi/sdk" CACHE PATH "Path to Pico SDK")
    endif()

    include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

    project(vos_picocalc C CXX ASM)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_CXX_STANDARD 17)

    pico_sdk_init()

    add_executable(vos_picocalc
        src/main.c
        src/hal/picocalc/picocalc_psram.c
        src/hal/picocalc/picocalc_display.c
        src/hal/picocalc/picocalc_keyboard.c
        src/hal/picocalc/picocalc_audio.c
        src/hal/picocalc/hal_picocalc.c
        src/gui/gfx.c
        src/gui/wm.c
        src/apps/app_sysinfo.c
        src/apps/app_calc.c
        src/apps/app_mines.c
        src/apps/app_notepad.c
        src/apps/app_settings.c
    )

    target_include_directories(vos_picocalc PRIVATE
        src
        src/hal/picocalc
    )

    target_compile_definitions(vos_picocalc PRIVATE VOS_PICOCALC=1)
    target_compile_options(vos_picocalc PRIVATE -Wall -Wextra -O2)

    target_link_libraries(vos_picocalc PRIVATE
        pico_stdlib
        hardware_spi
        hardware_dma
        hardware_i2c
        hardware_pwm
        hardware_clocks
        hardware_sync
    )

    # Enable USB stdio for debug serial logging; disable UART0 (optional)
    pico_enable_stdio_usb(vos_picocalc 1)
    pico_enable_stdio_uart(vos_picocalc 1)

    pico_add_extra_outputs(vos_picocalc)
endif()
