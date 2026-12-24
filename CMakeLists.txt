cmake_minimum_required(VERSION 3.13)

option(VOS_TARGET_SIM   "Build SDL2 desktop simulator instead of RP2350 PicoCalc firmware" OFF)
option(VOS_TARGET_TESTS "Build host C unit/integration tests" OFF)

file(GLOB VOS_MPY_PY_C "third_party/micropython_embed/py/*.c")
set(VOS_MPY_SOURCES
    ${VOS_MPY_PY_C}
    third_party/micropython_embed/extmod/modjson.c
    third_party/micropython_embed/extmod/modrandom.c
    third_party/micropython_embed/extmod/modre.c
    third_party/micropython_embed/extmod/modbinascii.c
    third_party/micropython_embed/extmod/modhashlib.c
    third_party/micropython_embed/extmod/modheapq.c
    third_party/micropython_embed/shared/runtime/gchelper_generic.c
)
set_source_files_properties(${VOS_MPY_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")

if(VOS_TARGET_TESTS)
    project(vos_tests C)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_EXTENSIONS ON)

    add_executable(vos_tests
        tests/test_storage.c
        src/core/vos_fs_common.c
        src/core/vos_config.c
        src/core/vos_log.c
        src/core/vos_time.c
        src/core/vos_screenshot.c
        src/core/vos_ftp.c
        src/hal/sim_sdl2/hal_fs_sim.c
    )
    target_include_directories(vos_tests PRIVATE src)
    target_compile_definitions(vos_tests PRIVATE VOS_SIM=1 VOS_TESTS=1)
    target_compile_options(vos_tests PRIVATE -Wall -Wextra -Werror -O2)

    add_executable(vos_vscript_tests
        tests/test_vscript.c
        src/vscript/vscript_compile.c
        src/vscript/vscript_vm.c
    )
    target_include_directories(vos_vscript_tests PRIVATE src)
    target_compile_definitions(vos_vscript_tests PRIVATE VOS_SIM=1 VOS_TESTS=1)
    target_compile_options(vos_vscript_tests PRIVATE -Wall -Wextra -Werror -O2)
    target_link_libraries(vos_vscript_tests PRIVATE m)

    add_executable(vos_sheet_tests
        tests/test_sheet.c
        src/core/vos_sheet.c
        src/core/vos_fs_common.c
        src/hal/sim_sdl2/hal_fs_sim.c
    )
    target_include_directories(vos_sheet_tests PRIVATE src)
    target_compile_definitions(vos_sheet_tests PRIVATE VOS_SIM=1 VOS_TESTS=1)
    target_compile_options(vos_sheet_tests PRIVATE -Wall -Wextra -Werror -O2)
    target_link_libraries(vos_sheet_tests PRIVATE m)

    add_executable(vos_python_tests
        tests/test_python.c
        src/python/vos_py.c
        src/python/modvos.c
        src/core/vos_fs_common.c
        src/hal/sim_sdl2/hal_fs_sim.c
        ${VOS_MPY_SOURCES}
    )
    target_include_directories(vos_python_tests PRIVATE
        src
        src/python
        third_party/micropython_embed
        third_party/micropython_embed/port
    )
    target_compile_definitions(vos_python_tests PRIVATE VOS_SIM=1 VOS_TESTS=1)
    target_compile_options(vos_python_tests PRIVATE -Wall -Wextra -O2)
    target_link_libraries(vos_python_tests PRIVATE m)

    add_executable(vos_cc_tests
        tests/test_cc.c
        src/cc/vos_cc_rt.c
        src/cc/vos_cc_sim.c
        src/core/vos_fs_common.c
        src/hal/sim_sdl2/hal_fs_sim.c
    )
    target_include_directories(vos_cc_tests PRIVATE src)
    target_compile_definitions(vos_cc_tests PRIVATE VOS_SIM=1 VOS_TESTS=1)
    target_compile_options(vos_cc_tests PRIVATE -Wall -Wextra -Werror -O2)
    target_link_options(vos_cc_tests PRIVATE -rdynamic)
    target_link_libraries(vos_cc_tests PRIVATE dl m)
elseif(VOS_TARGET_SIM)
    project(vos_sim C)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_EXTENSIONS ON)

    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED sdl2)

    add_executable(vos_sim
        src/main.c
        src/core/vos_fs_common.c
        src/core/vos_config.c
        src/core/vos_log.c
        src/core/vos_sheet.c
        src/core/vos_time.c
        src/core/vos_screenshot.c
        src/core/vos_ftp.c
        src/hal/sim_sdl2/hal_sim.c
        src/hal/sim_sdl2/hal_fs_sim.c
        src/hal/sim_sdl2/hal_bt_mouse_sim.c
        src/hal/sim_sdl2/hal_wifi_ntp_sim.c
        src/hal/sim_sdl2/hal_ftp_sim.c
        src/gui/gfx.c
        src/gui/modal.c
        src/gui/wm.c
        src/apps/app_sysinfo.c
        src/apps/app_files.c
        src/apps/app_vscript.c
        src/apps/app_sheet.c
        src/apps/app_calc.c
        src/apps/app_timer.c
        src/apps/app_terminal.c
        src/apps/app_ftp.c
        src/apps/app_mines.c
        src/apps/app_breakout.c
        src/apps/app_comets.c
        src/apps/app_pinball.c
        src/apps/app_notepad.c
        src/apps/app_settings.c
        src/vscript/vscript_compile.c
        src/vscript/vscript_vm.c
        src/python/vos_py.c
        src/python/modvos.c
        src/cc/vos_cc_rt.c
        src/cc/vos_cc_sim.c
        ${VOS_MPY_SOURCES}
    )

    target_include_directories(vos_sim PRIVATE
        src
        src/python
        third_party/micropython_embed
        third_party/micropython_embed/port
        ${SDL2_INCLUDE_DIRS}
    )

    target_compile_definitions(vos_sim PRIVATE VOS_SIM=1)
    target_compile_options(vos_sim PRIVATE -Wall -Wextra -O2 ${SDL2_CFLAGS_OTHER})
    target_link_options(vos_sim PRIVATE -rdynamic)
    target_link_libraries(vos_sim PRIVATE ${SDL2_LIBRARIES} dl m)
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
        src/core/vos_fs_common.c
        src/core/vos_config.c
        src/core/vos_log.c
        src/core/vos_sheet.c
        src/core/vos_time.c
        src/core/vos_screenshot.c
        src/core/vos_ftp.c
        src/hal/picocalc/picocalc_psram.c
        src/hal/picocalc/picocalc_display.c
        src/hal/picocalc/picocalc_keyboard.c
        src/hal/picocalc/picocalc_audio.c
        src/hal/picocalc/picocalc_sdcard.c
        src/hal/picocalc/picocalc_bt_mouse.c
        src/hal/picocalc/picocalc_wifi_ntp.c
        src/hal/picocalc/picocalc_ftp.c
        src/hal/picocalc/hal_fs_picocalc.c
        src/hal/picocalc/hal_picocalc.c
        src/gui/gfx.c
        src/gui/modal.c
        src/gui/wm.c
        src/apps/app_sysinfo.c
        src/apps/app_files.c
        src/apps/app_vscript.c
        src/apps/app_sheet.c
        src/apps/app_calc.c
        src/apps/app_timer.c
        src/apps/app_terminal.c
        src/apps/app_ftp.c
        src/apps/app_mines.c
        src/apps/app_breakout.c
        src/apps/app_comets.c
        src/apps/app_pinball.c
        src/apps/app_notepad.c
        src/apps/app_settings.c
        src/vscript/vscript_compile.c
        src/vscript/vscript_vm.c
        src/python/vos_py.c
        src/python/modvos.c
        src/cc/vos_cc_rt.c
        src/cc/vos_cc_arm.c
        src/cc/vos_cc_printf.S
        third_party/pshell_cc/cc_peep.c
        ${VOS_MPY_SOURCES}
        third_party/fatfs/ff.c
        third_party/fatfs/ffunicode.c
    )

    set_source_files_properties(
        src/cc/vos_cc_arm.c
        third_party/pshell_cc/cc_peep.c
        PROPERTIES COMPILE_OPTIONS "-w"
    )

    target_include_directories(vos_picocalc PRIVATE
        src
        src/python
        src/hal/picocalc
        third_party/pshell_cc
        third_party/fatfs
        third_party/micropython_embed
        third_party/micropython_embed/port
    )

    target_compile_definitions(vos_picocalc PRIVATE
        VOS_PICOCALC=1
        PICO_STACK_SIZE=0x1000
    )
    target_compile_options(vos_picocalc PRIVATE -Wall -Wextra -O2)

    target_link_libraries(vos_picocalc PRIVATE
        pico_stdlib
        pico_aon_timer
        pico_cyw43_arch_lwip_threadsafe_background
        pico_btstack_cyw43
        pico_btstack_ble
        pico_btstack_classic
        hardware_spi
        hardware_dma
        hardware_i2c
        hardware_pwm
        hardware_clocks
        hardware_sync
    )

    pico_enable_stdio_usb(vos_picocalc 1)
    pico_enable_stdio_uart(vos_picocalc 1)

    pico_add_extra_outputs(vos_picocalc)
endif()
