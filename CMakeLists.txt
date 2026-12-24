cmake_minimum_required(VERSION 3.16)

project(TraceBay VERSION 1.1 LANGUAGES CXX OBJCXX)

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
    PRIVATE Qt6::Quick
)

target_compile_definitions(appTraceBay
    PRIVATE TRACEBAY_BUILTIN_TEMPLATES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/templates"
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
