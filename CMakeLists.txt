cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbHeirloom VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

pb_add_plugin(PbHeirloom
    NAME        "FH Heirloom"
    CODE        Relc
    CATEGORIES  Fx Distortion
    SOURCES     Source/HeirloomDsp.cpp Source/HeirloomEditor.cpp Source/Plugin.cpp
    DSP_SOURCES Source/HeirloomDsp.cpp
    TEST        Tests/HeirloomTest.cpp
    STRINGS     Source/Strings.cpp)

# Texturen und Schriften des Editors (Barlow Condensed, Yesteryear: OFL; Special Elite: Apache 2.0 - Lizenzen in Resources/fonts)
juce_add_binary_data(PbHeirloomAssets
    HEADER_NAME HeirloomData.h
    NAMESPACE   HeirloomData
    SOURCES
        Resources/textures/wood.jpg
        Resources/textures/faceplate.jpg
        Resources/textures/brass.jpg
        Resources/textures/paper.jpg
        Resources/textures/glass-dust.png
        Resources/fonts/BarlowCondensed-SemiBold.ttf
        Resources/fonts/BarlowCondensed-Bold.ttf
        Resources/fonts/SpecialElite-Regular.ttf
        Resources/fonts/Yesteryear-Regular.ttf)
set_target_properties(PbHeirloomAssets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
target_link_libraries(PbHeirloom PRIVATE PbHeirloomAssets)

design_system_add_test()
