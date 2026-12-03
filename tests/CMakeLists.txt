# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(Qt6 REQUIRED COMPONENTS Test)

# The tests put fake music players and services on the D-Bus session bus. Run on
# the user's own bus, they would be seen by a galleond that is running (it took
# them for real players and changed theme). A private bus keeps them apart.
if(GALLEON_BUILD_DESKTOP AND NOT WIN32)
find_program(GALLEON_DBUS_RUN_SESSION dbus-run-session)
if(NOT GALLEON_DBUS_RUN_SESSION)
    message(WARNING "dbus-run-session not found: the tests will use the session bus of the user running them")
endif()
endif()

function(galleon_add_test name)
    add_executable(${name} ${name}.cpp ${ARGN})
    target_link_libraries(${name} PRIVATE galleon galleon_warnings Qt6::Test)
    if(GALLEON_DBUS_RUN_SESSION)
        add_test(NAME ${name} COMMAND ${GALLEON_DBUS_RUN_SESSION} -- $<TARGET_FILE:${name}>)
    elseif(WIN32)
        add_test(NAME ${name} COMMAND ${name} -o "${CMAKE_CURRENT_BINARY_DIR}/${name}.txt,txt")
    else()
        add_test(NAME ${name} COMMAND ${name})
    endif()
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/xdg-config;ASAN_OPTIONS=detect_leaks=1;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp"
    )
endfunction()

galleon_add_test(test_localcontrol)
target_link_libraries(test_localcontrol PRIVATE galleon_platform)
galleon_add_test(test_filetrust)
target_link_libraries(test_filetrust PRIVATE galleon_platform)
if(WIN32)
    target_compile_definitions(test_filetrust PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

galleon_add_test(test_keyinjector)
target_link_libraries(test_keyinjector PRIVATE galleon_keys)

galleon_add_test(test_layout)
galleon_add_test(test_protocol)
galleon_add_test(test_streamdeck FakeTransport.h)
galleon_add_test(test_endurance FakeTransport.h)

# Logic of tools/keyboard-read-probe, with a fake transport: never touches real hardware.
galleon_add_test(test_keyboardreadprobe FakeTransport.h ../tools/keyboard-read-probe/KeyboardReadProbe.cpp)
target_include_directories(test_keyboardreadprobe PRIVATE ../tools/keyboard-read-probe)

# lib/keyboard/, independent of Protocol/StreamDeck (see AGENTS.md); fake transport only.
galleon_add_test(test_keyboardlink FakeTransport.h)
target_link_libraries(test_keyboardlink PRIVATE galleon_keyboard)

# Live lighting safety layer of lib/keyboard/: pure code, nothing is sent anywhere.
galleon_add_test(test_keyboardlive)
target_link_libraries(test_keyboardlive PRIVATE galleon_keyboard)
galleon_add_test(test_keyidentity)
target_link_libraries(test_keyidentity PRIVATE galleon_keyboard)
galleon_add_test(test_keysignals)
target_link_libraries(test_keysignals PRIVATE galleon_keyboard)
galleon_add_test(test_gamekeys)
target_link_libraries(test_gamekeys PRIVATE galleon_keyboard)
galleon_add_test(test_keyreport)
target_link_libraries(test_keyreport PRIVATE galleon_keyboard)
galleon_add_test(test_reactiveglow)
target_link_libraries(test_reactiveglow PRIVATE galleon_keyboard)
galleon_add_test(test_ripple)
target_link_libraries(test_ripple PRIVATE galleon_keyboard)
galleon_add_test(test_appearance)
target_link_libraries(test_appearance PRIVATE galleon_keyboard)
galleon_add_test(test_keyboardmatrix)
target_link_libraries(test_keyboardmatrix PRIVATE galleon_keyboard)
galleon_add_test(test_skyeffects)
target_link_libraries(test_skyeffects PRIVATE galleon_keyboard)
galleon_add_test(test_suntimes)
target_link_libraries(test_suntimes PRIVATE galleon_keyboard)
galleon_add_test(test_skypalette)
target_link_libraries(test_skypalette PRIVATE galleon_keyboard)
galleon_add_test(test_appearanceplayer)
target_link_libraries(test_appearanceplayer PRIVATE galleon_keyboard)
galleon_add_test(test_livescene)
target_link_libraries(test_livescene PRIVATE galleon_keyboard)
galleon_add_test(test_calibrationflow)
target_link_libraries(test_calibrationflow PRIVATE galleon_keyboard)
galleon_add_test(test_keymap)
target_link_libraries(test_keymap PRIVATE galleon_keyboard)
galleon_add_test(test_keyboardyield)
target_link_libraries(test_keyboardyield PRIVATE galleon_keyboard)
galleon_add_test(test_keyboardrelease)
target_link_libraries(test_keyboardrelease PRIVATE galleon_keyboard)
galleon_add_test(test_keyboardlivelink)
target_link_libraries(test_keyboardlivelink PRIVATE galleon_keyboard)

# The argument parser and the process wait of tools/keyboard-watchdog (the tool itself is not built by default).
galleon_add_test(test_keyboardwatchdog ../tools/keyboard-watchdog/WatchdogArgs.cpp ../tools/keyboard-watchdog/ProcessWait.cpp)
target_include_directories(test_keyboardwatchdog PRIVATE ../tools/keyboard-watchdog)

# The installed program, run from a read-only copy with --dry-run (it opens no keyboard). Not on Windows: see test-setup.ps1.
if(TARGET galleon-keyboard-watchdog AND NOT WIN32)
    galleon_add_test(test_keyboardwatchdogtool)
    add_dependencies(test_keyboardwatchdogtool galleon-keyboard-watchdog)
    target_compile_definitions(test_keyboardwatchdogtool PRIVATE WATCHDOG_TOOL="$<TARGET_FILE:galleon-keyboard-watchdog>")
endif()

# galleon-key-signal: its arguments, the request it sends to the endpoint, the signal it holds on the bus, and the program run against a fake galleond (not on Windows: the
# program itself is only built and run there by the CI of the Setup).
if(TARGET key_signal_core)
    galleon_add_test(test_keysignaltool)
    target_link_libraries(test_keysignaltool PRIVATE key_signal_core)
    if(NOT WIN32)
        add_dependencies(test_keysignaltool galleon-key-signal)
        target_compile_definitions(test_keysignaltool PRIVATE KEY_SIGNAL_TOOL="$<TARGET_FILE:galleon-key-signal>")
    endif()
endif()

# Compile the real adapter against a fake C API: never enumerate real hardware.
add_executable(test_hidtransport test_hidtransport.cpp ../lib/src/HidTransport.cpp)
target_include_directories(test_hidtransport PRIVATE hidapi-stub ../lib/include)
target_link_libraries(test_hidtransport PRIVATE Qt6::Core Qt6::Test galleon_warnings)
add_test(NAME test_hidtransport COMMAND test_hidtransport)

galleon_add_test(test_audioendpoint)
target_link_libraries(test_audioendpoint PRIVATE galleon_smtc)

galleon_add_test(test_smtc)
target_link_libraries(test_smtc PRIVATE galleon_smtc)

if(NOT GALLEON_BUILD_DESKTOP)
    return()
endif()

# Daemon logic. The source folders let the tests use the real widget and the
# project's wallpapers.
function(galleond_add_test name)
    galleon_add_test(${name})
    target_link_libraries(${name} PRIVATE galleond_core)
    target_compile_definitions(${name} PRIVATE
        GALLEON_SOURCE_WIDGETS="${CMAKE_SOURCE_DIR}/widgets"
        GALLEON_SOURCE_WALLPAPERS="${CMAKE_SOURCE_DIR}/public/wallpaper"
        GALLEON_SOURCE_THEMES="${CMAKE_SOURCE_DIR}/themes"
    )
endfunction()

galleond_add_test(test_profiles)
galleond_add_test(test_profilestore)
galleond_add_test(test_initialpages)
# The idle notification of Wayland, against a small compositor of our own (libwayland-server): only when galleond is built with it.
if(GALLEON_WAYLAND_IDLE)
    find_package(PkgConfig QUIET)
    pkg_check_modules(WAYLAND_SERVER QUIET IMPORTED_TARGET wayland-server)
    if(WAYLAND_SERVER_FOUND)
        set(_idle_server_header ${GALLEON_WAYLAND_GEN_DIR}/ext-idle-notify-v1-server-protocol.h)
        add_custom_command(OUTPUT ${_idle_server_header}
            COMMAND ${GALLEON_WAYLAND_SCANNER} server-header ${GALLEON_WAYLAND_IDLE_XML} ${_idle_server_header}
            DEPENDS ${GALLEON_WAYLAND_IDLE_XML} VERBATIM)
        add_custom_target(galleond_wayland_server_header DEPENDS ${_idle_server_header})
        galleond_add_test(test_waylandinput)
        add_dependencies(test_waylandinput galleond_wayland_server_header)
        target_include_directories(test_waylandinput SYSTEM PRIVATE ${GALLEON_WAYLAND_GEN_DIR})
        target_link_libraries(test_waylandinput PRIVATE PkgConfig::WAYLAND_SERVER)
    endif()
endif()
galleond_add_test(test_wellknownapps)

add_executable(galleon_test_decoder FakeDecoder.cpp)
target_link_libraries(galleon_test_decoder PRIVATE Qt6::Core galleon_warnings)
galleond_add_test(test_windowswake)
target_compile_definitions(test_windowswake PRIVATE GALLEON_TEST_DECODER="$<TARGET_FILE:galleon_test_decoder>")
add_dependencies(test_windowswake galleon_test_decoder)

add_executable(galleon_test_launcher FakeLauncher.cpp)
target_link_libraries(galleon_test_launcher PRIVATE Qt6::Core galleon_warnings)
galleond_add_test(test_launchercache)
target_compile_definitions(test_launchercache PRIVATE GALLEON_TEST_LAUNCHER="$<TARGET_FILE:galleon_test_launcher>")
add_dependencies(test_launchercache galleon_test_launcher)

add_library(galleon_fake_presentmon SHARED FakePresentMonApi.cpp)
target_compile_definitions(galleon_fake_presentmon PRIVATE PRESENTMONAPI2_EXPORTS)
target_link_libraries(galleon_fake_presentmon PRIVATE Qt6::Core galleon_warnings)
galleon_add_test(test_presentmonapi)
target_link_libraries(test_presentmonapi PRIVATE galleon_presentmon_api)
target_compile_definitions(test_presentmonapi PRIVATE GALLEON_TEST_PM_LIBRARY="$<TARGET_FILE:galleon_fake_presentmon>")
add_dependencies(test_presentmonapi galleon_fake_presentmon)
if(WIN32)
    target_compile_definitions(test_presentmonapi PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_library(galleon_fake_gpu SHARED FakeGpuLibrary.cpp)
target_link_libraries(galleon_fake_gpu PRIVATE Qt6::Core galleon_warnings)
galleon_add_test(test_gpusensors)
target_link_libraries(test_gpusensors PRIVATE galleon_gpu_sensors)
target_compile_definitions(test_gpusensors PRIVATE GALLEON_TEST_GPU_LIBRARY="$<TARGET_FILE:galleon_fake_gpu>")
add_dependencies(test_gpusensors galleon_fake_gpu)

add_executable(galleon_test_capture FakeCapture.cpp)
target_link_libraries(galleon_test_capture PRIVATE Qt6::Core galleon_warnings)
galleond_add_test(test_gamecapture)
target_compile_definitions(test_gamecapture PRIVATE GALLEON_TEST_CAPTURE="$<TARGET_FILE:galleon_test_capture>")
add_dependencies(test_gamecapture galleon_test_capture)

galleond_add_test(test_homewidgets)
galleond_add_test(test_fpsreader)
galleond_add_test(test_gamemode)
galleond_add_test(test_gamekeysconfig)

galleon_add_test(test_updatechecker)
target_link_libraries(test_updatechecker PRIVATE bosun_core)

galleond_add_test(test_recording)
galleond_add_test(test_keyboardcontroller)
galleond_add_test(test_keyboardstate)
galleond_add_test(test_lightingcontroller)
galleond_add_test(test_lightingstate)
galleond_add_test(test_keymapfile)
galleond_add_test(test_appearancefile)
galleond_add_test(test_ringsettings)
galleond_add_test(test_lightingrestore)
galleond_add_test(test_keysignalsaccess)
galleond_add_test(test_gamekeyslighting)
galleond_add_test(test_keyglowaccess)
galleond_add_test(test_keyglowdriver)
galleond_add_test(test_rawkeyboard)
if(WIN32)
    galleond_add_test(test_windowsrawkeysource)
endif()
if(NOT WIN32)
    galleond_add_test(test_hidrawkeysource)
endif()
galleond_add_test(test_nightmode)
galleond_add_test(test_nightcontroller FakeTransport.h)
galleond_add_test(test_matrixring)
galleond_add_test(test_weatherplace)
galleond_add_test(test_inputactivity)
galleond_add_test(test_ledpositions)
galleond_add_test(test_atomicfile)
galleond_add_test(test_powermessages)
galleond_add_test(test_transporttrace)
if(NOT WIN32)
    galleond_add_test(test_processwatchdog)
    galleond_add_test(test_quitonsignals)
endif()
galleond_add_test(test_brightnesscurve)
galleond_add_test(test_brightnessscheduler)

if(WIN32)
    # Native desktop smoke rendering; Linux service/launcher tests stay on Linux.
    galleond_add_test(test_screenrenderer)
    galleon_add_test(test_windowsdesktop)
    target_link_libraries(test_windowsdesktop PRIVATE bosun_core)
    target_compile_definitions(test_windowsdesktop PRIVATE GALLEON_TEST_METADATA_DAEMON="$<TARGET_FILE:galleond>")
    add_dependencies(test_windowsdesktop galleond)
    return()
endif()

# The real galleond program answering --version, --help and a bad option (no device is opened for them).
galleon_add_test(test_daemoncommandline)
target_compile_definitions(test_daemoncommandline PRIVATE GALLEON_TEST_DAEMON="$<TARGET_FILE:galleond>")
add_dependencies(test_daemoncommandline galleond)

# The icons of the desktop's theme: one thread at a time, whoever asks.
galleond_add_test(test_themeicon)

galleond_add_test(test_wallpapercatalog)
galleond_add_test(test_screenrenderer)
galleond_add_test(test_pagesconfig)
galleond_add_test(test_storedzip)
galleond_add_test(test_themepackage)
galleond_add_test(test_themeinstall)
galleond_add_test(test_themeexport)
galleond_add_test(test_desktopentries)
galleond_add_test(test_pageseditor)
galleond_add_test(test_appsbackend)
galleond_add_test(test_tilerenderer)
galleond_add_test(test_mprisController)
galleond_add_test(test_pagescontroller FakeTransport.h)
galleond_add_test(test_coverloader)
galleond_add_test(test_screencontroller FakeTransport.h)
galleond_add_test(test_endurance_screen FakeTransport.h)
galleond_add_test(test_videothumbnails)
galleond_add_test(test_videoprobe)
galleond_add_test(test_nowplaying_flow FakeTransport.h)
galleond_add_test(test_screensaver FakeTransport.h)
galleond_add_test(test_matrixrain FakeTransport.h)
galleond_add_test(test_modes_flow FakeTransport.h)
galleond_add_test(test_usage)
galleond_add_test(test_pageorder)

# Galleon Bosun, the settings window.
galleon_add_test(test_tabwidths)
target_link_libraries(test_tabwidths PRIVATE bosun_core)

# The image provider of the window, asked by the GUI thread and by the image loader thread together.
galleon_add_test(test_tileprovider)
target_link_libraries(test_tileprovider PRIVATE bosun_core)

galleon_add_test(test_languages)
target_link_libraries(test_languages PRIVATE bosun_core)

# The KDE plasmoid with a stand-in for Plasma's PlasmoidItem (tests/qml_stubs): Plasma itself is not needed.
galleon_add_test(test_plasmoid)
target_link_libraries(test_plasmoid PRIVATE Qt6::Quick)
target_compile_definitions(test_plasmoid PRIVATE
    GALLEON_SOURCE_PLASMOID="${CMAKE_SOURCE_DIR}/plasmoid"
    GALLEON_SOURCE_WIDGETS="${CMAKE_SOURCE_DIR}/widgets"
    GALLEON_TEST_QML_STUBS="${CMAKE_CURRENT_SOURCE_DIR}/qml_stubs")

galleon_add_test(test_bosun)
target_link_libraries(test_bosun PRIVATE bosun_core)
galleon_add_test(test_videoadvice)
target_link_libraries(test_videoadvice PRIVATE bosun_core)
galleon_add_test(test_traymenu)
target_link_libraries(test_traymenu PRIVATE bosun_core)
galleon_add_test(test_filenames)
target_link_libraries(test_filenames PRIVATE bosun_core)
galleon_add_test(test_wallpaperlibrary)
target_link_libraries(test_wallpaperlibrary PRIVATE bosun_core)
galleon_add_test(test_daemonstatus)
target_link_libraries(test_daemonstatus PRIVATE bosun_core)
galleon_add_test(test_brightnesscurvemodel)
target_link_libraries(test_brightnesscurvemodel PRIVATE bosun_core)
galleon_add_test(test_keyboardstatewatcher)
target_link_libraries(test_keyboardstatewatcher PRIVATE bosun_core)
galleon_add_test(test_appearancestore)
target_link_libraries(test_appearancestore PRIVATE bosun_core)
galleon_add_test(test_ringstore)
target_link_libraries(test_ringstore PRIVATE bosun_core)
galleon_add_test(test_keysignalrequest)
target_link_libraries(test_keysignalrequest PRIVATE bosun_core)
galleon_add_test(test_keysignalsstore)
target_link_libraries(test_keysignalsstore PRIVATE bosun_core)
galleon_add_test(test_keyglowstore)
target_link_libraries(test_keyglowstore PRIVATE bosun_core)
galleon_add_test(test_lightingrestorestore)
target_link_libraries(test_lightingrestorestore PRIVATE bosun_core)
galleon_add_test(test_nightstatestore)
target_link_libraries(test_nightstatestore PRIVATE bosun_core)

galleon_add_test(test_keycalibration)
target_link_libraries(test_keycalibration PRIVATE bosun_core)
galleon_add_test(test_lightingstatewatcher)
target_link_libraries(test_lightingstatewatcher PRIVATE bosun_core)
galleon_add_test(test_pagename)
target_link_libraries(test_pagename PRIVATE bosun_core)
galleon_add_test(test_cropmath)
target_link_libraries(test_cropmath PRIVATE bosun_core)
galleon_add_test(test_videoconverter)
target_link_libraries(test_videoconverter PRIVATE bosun_core)
