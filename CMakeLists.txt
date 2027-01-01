cmake_minimum_required(VERSION 3.25)

project(juceDjApp VERSION 0.9.21 LANGUAGES C CXX)

# Use modern C++ by default
set(CMAKE_CXX_STANDARD 17)

# Set Release as default build type if not specified
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Static linking configuration
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static libraries")

# JUCE static linking options
set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "Don't build JUCE Extras")
set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "Don't build JUCE Examples")

# Windows-specific static runtime settings
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# for clang-tidy (this enables finding system header files)
if(CMAKE_EXPORT_COMPILE_COMMANDS)
    set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
endif()

# Fetch JUCE and taglib dependencies via FetchContent (or local lib/ overrides
# for offline builds).
include(FetchContent)

set(FETCHCONTENT_QUIET OFF)

if (EXISTS "${CMAKE_SOURCE_DIR}/lib/JUCE/CMakeLists.txt")
    message(STATUS "Using local offline JUCE from ${CMAKE_SOURCE_DIR}/lib/JUCE")
    FetchContent_Declare(
        JUCE
        SOURCE_DIR "${CMAKE_SOURCE_DIR}/lib/JUCE")
else()
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a) # 9.0.7
endif()

if (EXISTS "${CMAKE_SOURCE_DIR}/lib/taglib/CMakeLists.txt")
    message(STATUS "Using local offline taglib from ${CMAKE_SOURCE_DIR}/lib/taglib")
    FetchContent_Declare(
        taglib
        SOURCE_DIR "${CMAKE_SOURCE_DIR}/lib/taglib")
else()
    FetchContent_Declare(
        taglib
        GIT_REPOSITORY https://github.com/taglib/taglib.git
        GIT_TAG        016379cdfc04346686d0d97293ce4b08308233c8) # v2.3.2
endif()

FetchContent_MakeAvailable(JUCE taglib)

juce_add_gui_app(juceDjApp
    PRODUCT_NAME "VirtualDecks"
    COMPANY_NAME "Pro-Grammer"
    COMPANY_COPYRIGHT "Copyright (c) 2025 Pro-Grammer"
    COMPANY_WEBSITE "https://pro-grammer.de"
    COMPANY_EMAIL "info@pro-grammer.de"
    VERSION "${PROJECT_VERSION}"
    ICON_BIG "${CMAKE_SOURCE_DIR}/assets/logo.png")

# Generate the JUCE aggregated header for the top-level app target so
# `#include <JuceHeader.h>` resolves from sources under `src/`
juce_generate_juce_header(juceDjApp)

# Bundle project assets into JUCE BinaryData and expose to the app target
set(VirtualDecksBinaryData_SOURCES)

# Image / data assets
foreach(_asset IN ITEMS
    logo.png
)
    if(EXISTS "${CMAKE_SOURCE_DIR}/assets/${_asset}")
        list(APPEND VirtualDecksBinaryData_SOURCES "${CMAKE_SOURCE_DIR}/assets/${_asset}")
    endif()
endforeach()

# SVG icons (existing controls + Phase 1 modern UI icon set)
foreach(_svg IN ITEMS
    horizontalKnob.svg
    verticalKnob.svg
    playButton.svg
    playButtonHover.svg
    pauseButton.svg
    pauseButtonHover.svg
    loadButton.svg
    loadButtonHover.svg
    iconSettings.svg
    iconSettingsHover.svg
    iconCues.svg
    iconGrid.svg
    iconJump.svg
    iconLoop.svg
    iconQuantize.svg
    iconSync.svg
    iconPadFx.svg
    iconBeatFx.svg
    iconReleaseFx.svg
    iconHeadphone.svg
    iconSyncBolt.svg
    iconBpmTap.svg
    iconNudgeLeft.svg
    iconNudgeRight.svg
    iconClose.svg
    iconChainOpen.svg
    iconChainClosed.svg
)
    if(EXISTS "${CMAKE_SOURCE_DIR}/assets/${_svg}")
        list(APPEND VirtualDecksBinaryData_SOURCES "${CMAKE_SOURCE_DIR}/assets/${_svg}")
    endif()
endforeach()

if(VirtualDecksBinaryData_SOURCES)
    juce_add_binary_data(VirtualDecksBinaryData SOURCES ${VirtualDecksBinaryData_SOURCES})
    target_link_libraries(juceDjApp PRIVATE VirtualDecksBinaryData)
    target_include_directories(juceDjApp PRIVATE "${CMAKE_BINARY_DIR}/VirtualDecksBinaryData_artefacts/JuceLibraryCode")
endif()

# We want all source code in the src directory
file(GLOB_RECURSE SourceFiles CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")

# No, we don't want our source buried in extra nested folders
set_target_properties("${PROJECT_NAME}" PROPERTIES FOLDER "")

# Benennt die physische Datei in 'VirtualDecks.exe' um
set_target_properties(juceDjApp PROPERTIES OUTPUT_NAME "VirtualDecks")

# The IDE/source tree should look like the source tree
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/src PREFIX "Source" FILES ${SourceFiles})
target_sources("${PROJECT_NAME}" PRIVATE ${SourceFiles})

target_link_libraries(juceDjApp PRIVATE
    juce::juce_analytics
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_core
    juce::juce_data_structures
    juce::juce_graphics
    juce::juce_gui_basics
    # juce::juce_gui_extra  # disabled to avoid optional WebKit dependency on this host
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
    tag)

if(taglib_POPULATED)
    get_property(tag_dirs DIRECTORY "${taglib_SOURCE_DIR}/taglib" PROPERTY INCLUDE_DIRECTORIES)
    target_include_directories(juceDjApp PRIVATE ${tag_dirs} "${taglib_SOURCE_DIR}" "${taglib_SOURCE_DIR}/taglib")
endif()

target_compile_definitions(juceDjApp PRIVATE
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

# Enable JACK audio backend so JUCE can enumerate PipeWire/JACK sinks.
# On modern Linux, pipewire-jack provides this and exposes individual device
# sinks (Headphones, Speakers, etc.) that are invisible through raw ALSA.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(JACK QUIET jack)
endif()
if(JACK_FOUND)
    message(STATUS "JACK found (${JACK_VERSION}); enabling JUCE_JACK backend")
    target_compile_definitions(juceDjApp PRIVATE JUCE_JACK=1)
    target_include_directories(juceDjApp PRIVATE ${JACK_INCLUDE_DIRS})
    target_link_directories(juceDjApp PRIVATE ${JACK_LIBRARY_DIRS})
    target_link_libraries(juceDjApp PRIVATE ${JACK_LIBRARIES})
else()
    message(STATUS "JACK not found; headphone output will use ALSA only")
endif()

# ============================================================================
# Install and Packaging Configuration
# ============================================================================

if(WIN32)
    # Windows NSIS installer configuration
    set(CPACK_GENERATOR "NSIS")
    set(CPACK_PACKAGE_NAME "VirtualDecks")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_VENDOR "Pro-Grammer")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "VirtualDecks - Cross-platform DJ application")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "VirtualDecks")
    
    # NSIS specific settings
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_CREATE_ICONS_EXTRA "CreateDirectory '$SMPROGRAMS\\\\$STARTMENU_FOLDER'\nCreateShortCut '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\VirtualDecks.lnk' '$INSTDIR\\\\bin\\\\VirtualDecks.exe'")
    set(CPACK_NSIS_DELETE_ICONS_EXTRA "Delete '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\VirtualDecks.lnk'")
    
    # Ändere diese Zeilen in deiner CPack-Konfiguration:
    set(CPACK_NSIS_EXECUTABLE_NAME "VirtualDecks")
    set(CPACK_PACKAGE_EXECUTABLE "VirtualDecks;VirtualDecks Warrior")

    # Install target
    install(TARGETS juceDjApp
        RUNTIME DESTINATION bin
        COMPONENT applications
    )
    
    # Install assets
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/assets/
        DESTINATION assets
        COMPONENT assets
        PATTERN "*.json"
        PATTERN "*.png"
        PATTERN "*.svg"
    )
    
    # Only package the things we actually want!
    set(CPACK_COMPONENTS_ALL applications assets)
    
    include(CPack)
elseif(UNIX AND NOT APPLE)
    # Linux-specific icon installation for desktop integration
    # Install icon to standard freedesktop.org hicolor locations (lowercase name matches Icon= key)
    install(FILES "${CMAKE_SOURCE_DIR}/assets/logo.png"
        DESTINATION share/icons/hicolor/512x512/apps/
        RENAME virtualdecks.png
        COMPONENT applications)

    install(FILES "${CMAKE_SOURCE_DIR}/assets/logo.png"
        DESTINATION share/icons/hicolor/256x256/apps/
        RENAME virtualdecks.png
        COMPONENT applications)

    # Install .desktop file for start menu / application launcher
    install(FILES "${CMAKE_SOURCE_DIR}/virtualdecks.desktop"
        DESTINATION share/applications/
        COMPONENT applications)

    install(TARGETS juceDjApp
        RUNTIME DESTINATION bin
        COMPONENT applications)
endif()

option(VD_BUILD_TESTS "Build the automated tests" OFF)
if(VD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()