cmake_minimum_required(VERSION 3.16)

project(TraceBay VERSION 1.3 LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(QT_QML_GENERATE_QMLLS_INI ON)

find_package(Qt6 REQUIRED COMPONENTS Quick)

qt_standard_project_setup(REQUIRES 6.8)

# Content of downloaded design from Figma to Qt or similar
if (EXISTS "${CMAKE_CURRENT_LIST_DIR}/importedcontent/CMakeLists.txt")
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/importedcontent)
endif()

set(MACOS_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/AppIcon.icns")
set_source_files_properties(${MACOS_APP_ICON} PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources"
)

add_library(vterm_static STATIC
    third_party/libvterm/src/encoding.c
    third_party/libvterm/src/keyboard.c
    third_party/libvterm/src/mouse.c
    third_party/libvterm/src/parser.c
    third_party/libvterm/src/pen.c
    third_party/libvterm/src/screen.c
    third_party/libvterm/src/state.c
    third_party/libvterm/src/unicode.c
    third_party/libvterm/src/vterm.c
)
target_include_directories(vterm_static
    PUBLIC third_party/libvterm/include
    PRIVATE third_party/libvterm/src
)
target_compile_options(vterm_static PRIVATE
    -Wno-unused-parameter
    -Wno-sign-compare
    -Wno-missing-field-initializers
)

qt_add_executable(appTraceBay
    main.cpp
    MacWindowStyle.h
    MacWindowStyle.mm
    ${MACOS_APP_ICON}
)

qt_add_qml_module(appTraceBay
    URI TraceBay
    DEPENDENCIES
        QtQuick
        QtQml.Models
    SOURCES
        ThemeManager.h
        ThemeManager.cpp
        AppSettings.h
        AppSettings.cpp
        ProjectManager.h
        ProjectManager.cpp
        TemplateManager.h
        TemplateManager.cpp
        ToolchainManager.h
        ToolchainManager.cpp
        BuildManager.h
        BuildManager.cpp
        CodeEditorEngine.h
        CodeEditorEngine.cpp
        DebugManager.h
        DebugManager.cpp
        DiagnosticsManager.h
        DiagnosticsManager.cpp
        DisassemblyManager.h
        DisassemblyManager.cpp
        SerialManager.h
        SerialManager.cpp
        TerminalWidget.h
        TerminalWidget.cpp
    QML_FILES
        Main.qml
        ToolchainDialog.qml
        CodeEditor.qml
        DebugSidebar.qml
        GlobalSearchSidebar.qml
        SerialAssistantWindow.qml
        SettingsDialog.qml
        NewProjectDialog.qml
        SaveTemplateDialog.qml
        CreateDriverDialog.qml
        DisassemblyAnalyzerWindow.qml
    RESOURCES
        assets/AppIcon.png
        assets/AppIconTight.png
        assets/icon_settings_light.png
        assets/icon_settings_dark.png
        assets/icon_settings_accent_light.png
        assets/icon_settings_accent_dark.png
        assets/icon_theme_light.png
        assets/icon_theme_dark.png
        assets/icon_theme_accent_light.png
        assets/icon_theme_accent_dark.png
)

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
set_target_properties(appTraceBay PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.tracebay.ide"
    MACOSX_BUNDLE_BUNDLE_NAME "TraceBay"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE_ICON_FILE "AppIcon.icns"
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

target_link_libraries(appTraceBay
    PRIVATE Qt6::Quick vterm_static
)

if(APPLE)
    find_library(APPKIT_LIBRARY AppKit REQUIRED)
    target_link_libraries(appTraceBay PRIVATE ${APPKIT_LIBRARY})
endif()

install(TARGETS appTraceBay
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
