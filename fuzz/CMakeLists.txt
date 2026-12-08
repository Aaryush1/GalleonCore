# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "GALLEON_FUZZ requires Clang (libFuzzer)")
endif()

# The protocol layer has no Qt or hidapi dependency, so it is compiled
# directly into the fuzzer.
add_executable(fuzz_input_report
    fuzz_input_report.cpp
    ${PROJECT_SOURCE_DIR}/lib/src/Protocol.cpp
)
target_include_directories(fuzz_input_report PRIVATE ${PROJECT_SOURCE_DIR}/lib/include)
target_compile_options(fuzz_input_report PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_input_report PRIVATE -fsanitize=fuzzer,address,undefined)

# The keyboard's live-lighting allowlist: pure code, compiled directly into the fuzzer.
add_executable(fuzz_live_guard
    fuzz_live_guard.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LiveCommandGuard.cpp
)
target_include_directories(fuzz_live_guard PRIVATE ${PROJECT_SOURCE_DIR}/lib/keyboard/include)
target_compile_options(fuzz_live_guard PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_live_guard PRIVATE -fsanitize=fuzzer,address,undefined)

# An SVG texture of a keys effect: untrusted, from anybody. Pure code, compiled directly into the fuzzer.
add_executable(fuzz_svg_texture
    fuzz_svg_texture.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/SvgTexture.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/SvgImage.cpp
)
target_include_directories(fuzz_svg_texture PRIVATE ${PROJECT_SOURCE_DIR}/lib/keyboard/include)
target_compile_options(fuzz_svg_texture PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_svg_texture PRIVATE -fsanitize=fuzzer,address,undefined)

# The keyboard's input report (the keys down): pure code, compiled directly into the fuzzer.
add_executable(fuzz_key_report
    fuzz_key_report.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/KeyReport.cpp
)
target_include_directories(fuzz_key_report PRIVATE ${PROJECT_SOURCE_DIR}/lib/keyboard/include)
target_compile_options(fuzz_key_report PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_key_report PRIVATE -fsanitize=fuzzer,address,undefined)

if(NOT GALLEON_BUILD_DESKTOP)
    return()
endif()

# The live lighting link: it reads what the keyboard says, so it is fed random answers. It needs Qt Core only for
# the QString of the transport interface.
add_executable(fuzz_live_link
    fuzz_live_link.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LiveLink.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/CheckedLink.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/Exchange.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LiveCommandGuard.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LiveFrame.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LivePolicy.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LiveRelease.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LiveRequests.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/LiveYield.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/BragiReply.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/KeyboardLink.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/BragiFrame.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/Brightness.cpp
)
target_include_directories(fuzz_live_link PRIVATE ${PROJECT_SOURCE_DIR}/lib/keyboard/include ${PROJECT_SOURCE_DIR}/lib/keyboard/src ${PROJECT_SOURCE_DIR}/lib/include)
target_link_libraries(fuzz_live_link PRIVATE Qt6::Core)
target_compile_options(fuzz_live_link PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_live_link PRIVATE -fsanitize=fuzzer,address,undefined)

# The pages file parser needs Qt Core (JSON), and the protocol header for the
# key and dial counts.
add_executable(fuzz_pages_config
    fuzz_pages_config.cpp
    ${PROJECT_SOURCE_DIR}/daemon/PagesConfig.cpp
    ${PROJECT_SOURCE_DIR}/daemon/KeyInjector.cpp
    ${PROJECT_SOURCE_DIR}/daemon/ProfileNames.cpp
    ${PROJECT_SOURCE_DIR}/daemon/DesktopEntries.cpp
    ${PROJECT_SOURCE_DIR}/daemon/WellKnownApps.cpp
)
target_include_directories(fuzz_pages_config PRIVATE ${PROJECT_SOURCE_DIR}/lib/include ${PROJECT_SOURCE_DIR}/daemon)
target_link_libraries(fuzz_pages_config PRIVATE Qt6::Core)
target_compile_options(fuzz_pages_config PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_pages_config PRIVATE -fsanitize=fuzzer,address,undefined)

# The keys that a game lights, read from widgets.json (a file a person can edit): Qt Core and the pure model of lib/keyboard.
add_executable(fuzz_game_keys_config
    fuzz_game_keys_config.cpp
    ${PROJECT_SOURCE_DIR}/daemon/GameKeysConfig.cpp
    ${PROJECT_SOURCE_DIR}/daemon/KeysFxFileName.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/GameKeys.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/KeyIdentity.cpp
)
target_include_directories(fuzz_game_keys_config PRIVATE ${PROJECT_SOURCE_DIR}/lib/keyboard/include ${PROJECT_SOURCE_DIR}/daemon)
target_link_libraries(fuzz_game_keys_config PRIVATE Qt6::Core)
target_compile_options(fuzz_game_keys_config PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_game_keys_config PRIVATE -fsanitize=fuzzer,address,undefined)

# The colours of the keyboard that follow the screensaver's video: the image comes from a decoder, so it is untrusted. Pure code, compiled directly into the fuzzer.
add_executable(fuzz_screensaver_leds
    fuzz_screensaver_leds.cpp
    ${PROJECT_SOURCE_DIR}/daemon/ScreensaverLeds.cpp
)
target_include_directories(fuzz_screensaver_leds PRIVATE ${PROJECT_SOURCE_DIR}/lib/keyboard/include ${PROJECT_SOURCE_DIR}/daemon)
target_compile_options(fuzz_screensaver_leds PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_screensaver_leds PRIVATE -fsanitize=fuzzer,address,undefined)

# The choice file "the keyboard follows the screensaver": untrusted, read from disk. Qt Core only.
add_executable(fuzz_screensaver_follow
    fuzz_screensaver_follow.cpp
    ${PROJECT_SOURCE_DIR}/daemon/ScreensaverFollowAccess.cpp
    ${PROJECT_SOURCE_DIR}/daemon/AtomicFile.cpp
)
target_include_directories(fuzz_screensaver_follow PRIVATE ${PROJECT_SOURCE_DIR}/daemon)
target_link_libraries(fuzz_screensaver_follow PRIVATE Qt6::Core)
target_compile_options(fuzz_screensaver_follow PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_screensaver_follow PRIVATE -fsanitize=fuzzer,address,undefined)

# The theme file reader: the stored-zip container and the theme validator, which
# runs the pages file parser on the manifest.
add_executable(fuzz_theme_package
    fuzz_theme_package.cpp
    ${PROJECT_SOURCE_DIR}/daemon/StoredZip.cpp
    ${PROJECT_SOURCE_DIR}/daemon/ThemePackage.cpp
    ${PROJECT_SOURCE_DIR}/daemon/PagesConfig.cpp
    ${PROJECT_SOURCE_DIR}/daemon/KeyInjector.cpp
    ${PROJECT_SOURCE_DIR}/daemon/ProfileNames.cpp
    ${PROJECT_SOURCE_DIR}/daemon/DesktopEntries.cpp
    ${PROJECT_SOURCE_DIR}/daemon/WellKnownApps.cpp
)
target_include_directories(fuzz_theme_package PRIVATE ${PROJECT_SOURCE_DIR}/lib/include ${PROJECT_SOURCE_DIR}/daemon)
target_link_libraries(fuzz_theme_package PRIVATE Qt6::Core)
target_compile_options(fuzz_theme_package PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_theme_package PRIVATE -fsanitize=fuzzer,address,undefined)

# A keys effect file (*.keys-fx): untrusted, from anybody. Qt Core and the pure model of lib/keyboard.
add_executable(fuzz_keys_fx_file
    fuzz_keys_fx_file.cpp
    ${PROJECT_SOURCE_DIR}/daemon/KeysFxFile.cpp
    ${PROJECT_SOURCE_DIR}/daemon/GameKeysConfig.cpp
    ${PROJECT_SOURCE_DIR}/daemon/KeysFxFileName.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/KeysFx.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/SvgTexture.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/SvgImage.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/Ripple.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/GameKeys.cpp
    ${PROJECT_SOURCE_DIR}/lib/keyboard/src/KeyIdentity.cpp
)
target_include_directories(fuzz_keys_fx_file PRIVATE ${PROJECT_SOURCE_DIR}/lib/keyboard/include ${PROJECT_SOURCE_DIR}/daemon)
target_link_libraries(fuzz_keys_fx_file PRIVATE Qt6::Core)
target_compile_options(fuzz_keys_fx_file PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_keys_fx_file PRIVATE -fsanitize=fuzzer,address,undefined)

# The message that a second Bosun hands to a running one (a .keys-fx file name): untrusted, from any program of the user. Qt Core and Qt Network (the socket class
# of the same file is linked in, never run).
add_executable(fuzz_file_handoff
    fuzz_file_handoff.cpp
    ${PROJECT_SOURCE_DIR}/bosun/FileHandoff.cpp
)
target_include_directories(fuzz_file_handoff PRIVATE ${PROJECT_SOURCE_DIR}/bosun)
target_link_libraries(fuzz_file_handoff PRIVATE Qt6::Core Qt6::Network)
target_compile_options(fuzz_file_handoff PRIVATE -fsanitize=fuzzer,address,undefined)
target_link_options(fuzz_file_handoff PRIVATE -fsanitize=fuzzer,address,undefined)

