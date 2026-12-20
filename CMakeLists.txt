cmake_minimum_required(VERSION 3.22)

project("Quester" VERSION 1.7.3 LANGUAGES CXX)

message(STATUS "Project: ${PROJECT_NAME} ${PROJECT_VERSION}")
message(STATUS "Source dir: ${PROJECT_SOURCE_DIR}")

# C++23
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Qt6 automoc/autouic/autorscc
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Qt6 policies
set(QT_NO_PRIVATE_MODULE_WARNING ON)
if(POLICY CMP0158)
    cmake_policy(SET CMP0158 NEW)
endif()

# Default build type
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(STATUS "Setting build type to 'Release'")
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()

# macOS settings
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "Architectures")
endif()

# =============================================================================
# DEPENDENCIES
# =============================================================================

# Extra CMake Modules (for KDE)
find_package(ECM 6.8 REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})

# Qt6
find_package(Qt6 6.8 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    QmlModels
    Network
    Multimedia
    Sql
    Concurrent
    Xml
    OpenGL
)

# D-Bus exists on desktop Linux only (MPRIS) — Android has no D-Bus.
if(UNIX AND NOT APPLE AND NOT ANDROID)
    find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)
endif()

qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

# KDE Frameworks 6
find_package(KF6 6.8 REQUIRED COMPONENTS
    Kirigami
    KirigamiPlatform
    Config
    ConfigWidgets
    CoreAddons
    I18n
    Notifications
    WidgetsAddons
    KIO
)

# D-Bus-backed frameworks: desktop Linux only (MPRIS, system tray)
if(UNIX AND NOT APPLE AND NOT ANDROID)
    find_package(KF6 6.8 REQUIRED COMPONENTS DBusAddons StatusNotifierItem)
endif()

if(UNIX AND NOT APPLE AND NOT ANDROID)
    include(KDEInstallDirs)
    include(KDECMakeSettings)
endif()

# TagLib for metadata
find_package(Taglib 2.0 REQUIRED)
get_target_property(TAGLIB_INCLUDE_DIR Taglib::Taglib INTERFACE_INCLUDE_DIRECTORIES)
get_filename_component(TAGLIB_INCLUDE_ROOT "${TAGLIB_INCLUDE_DIR}" DIRECTORY)

# Prefer libunwind for crash backtraces when available.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(LIBUNWIND QUIET IMPORTED_TARGET libunwind)
endif()

# libav is optional: it gives the visualizer a source on a platform that has no
# loopback capture to tap (PureDarwin has no input device, no PulseAudio and no
# PipeWire) by decoding the track that is already playing.  Without ffmpeg's
# development files the feature is simply left out and the tap-based sources are
# the only ones available.
if(PkgConfig_FOUND AND NOT ANDROID)
    # libavutil 57 is FFmpeg 5.1, the first release whose AVFrame exposes
    # best_effort_timestamp as a public field (the accessor is gone in FFmpeg 7).
    pkg_check_modules(LIBAV QUIET IMPORTED_TARGET libavformat libavcodec libavutil>=57 libswresample)
endif()

# Linux audio (PulseAudio/PipeWire)
if(UNIX AND NOT APPLE AND NOT ANDROID)
    pkg_check_modules(PULSEAUDIO REQUIRED IMPORTED_TARGET libpulse)
    pkg_check_modules(LIBPULSE_SIMPLE REQUIRED IMPORTED_TARGET libpulse-simple)
    pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
    pkg_check_modules(SPA REQUIRED IMPORTED_TARGET libspa-0.2)
endif()

# FFT Library (for GIST visualizer)
option(USE_SYSTEM_FFTW "Prefer system FFTW over Kiss FFT" OFF)

# PureDarwin: this platform has no Accelerate framework headers, and its
# Accelerate implementation is missing vDSP_fft_zip/vDSP_zvmags, so allow the
# vendored kiss_fft backend that the other platforms already use.
option(QUESTER_USE_KISS_FFT "Use the vendored kiss_fft instead of Apple Accelerate" OFF)

if(APPLE AND QUESTER_USE_KISS_FFT)
    message(STATUS "Apple platform - using Kiss FFT (Accelerate disabled)")
    set(GIST_USE_FFT "KISS")
    add_compile_definitions(USE_KISS_FFT)
elseif(APPLE)
    message(STATUS "Apple platform - using Accelerate FFT")
    set(GIST_USE_FFT "ACCELERATE")
elseif(UNIX AND NOT ANDROID)
    find_path(FFTW3_INCLUDE_DIR fftw3.h)
    find_library(FFTW3_LIBRARY NAMES fftw3)

    if(FFTW3_INCLUDE_DIR AND FFTW3_LIBRARY)
        message(STATUS "Using FFTW")
        set(GIST_USE_FFT "FFTW")
        if(NOT TARGET FFTW3::FFTW)
            add_library(FFTW3::FFTW UNKNOWN IMPORTED)
            set_target_properties(FFTW3::FFTW PROPERTIES
                IMPORTED_LOCATION "${FFTW3_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${FFTW3_INCLUDE_DIR}"
            )
        endif()
    else()
        message(STATUS "FFTW3 not found - using Kiss FFT")
        set(GIST_USE_FFT "KISS")
    endif()
else()
    set(GIST_USE_FFT "KISS")
    add_compile_definitions(USE_KISS_FFT)
endif()

# =============================================================================
# GIST SUBMODULE
# =============================================================================
add_subdirectory(vendor/gist)

enable_testing()
add_subdirectory(tests)

# =============================================================================
# RESOURCES
# =============================================================================
qt_add_resources(quester_resources resources/resources.qrc)

# =============================================================================
# QUESTER LIBRARY (Backend: Database, Scanner, Metadata, Cover Art, MusicBrainz)
# =============================================================================
add_library(QuesterLibrary SHARED
    src/library/librarydatabase.cpp
    src/library/trackmetadata.cpp
    src/library/medialibraryscanner.cpp
    src/library/coverartprovider.cpp
    src/library/musicbrainzlookup.cpp
    src/library/jellyfinclient.cpp
    src/library/jellyfinclient.h
)

target_include_directories(QuesterLibrary
    PUBLIC
        "${TAGLIB_INCLUDE_ROOT}"
    PRIVATE
        src
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/gist/src
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/gist/libs/kiss_fft130
)

target_compile_definitions(QuesterLibrary PRIVATE
    "QT_QML_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\""
)

target_link_libraries(QuesterLibrary PRIVATE
    Qt6::Core
    Qt6::Sql
    Qt6::Network
    Qt6::Xml
    KF6::CoreAddons
    KF6::KIOCore
    KF6::KIOWidgets
    Gist
)
target_link_libraries(QuesterLibrary PUBLIC Taglib::Taglib)

# =============================================================================
# QUESTER PLAYER (Playback: MediaPlayer, Queue, Playlist, Audio Output)
# =============================================================================
add_library(QuesterPlayer SHARED
    src/player/mediaplayermanager.cpp
    src/player/queuemanager.cpp
    src/player/gistaudioanalyzer.cpp
    src/player/gistaudioanalyzer.h
    src/player/playlistmanager.cpp
    src/player/audiooutputselector.cpp
    src/player/mediaservice.h
)

# Foreground media-playback service glue: JNI on Android, stub elsewhere.
if(ANDROID)
    target_sources(QuesterPlayer PRIVATE src/player/mediaservice_android.cpp)
else()
    target_sources(QuesterPlayer PRIVATE src/player/mediaservice_stub.cpp)
endif()

target_link_libraries(QuesterPlayer PRIVATE
    Qt6::Core
    Qt6::Multimedia
    Qt6::Widgets
    Qt6::Sql
    QuesterLibrary
    Gist
)

target_include_directories(QuesterPlayer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/library
)

if(UNIX AND NOT APPLE AND NOT ANDROID)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(GSTREAMER_APP QUIET IMPORTED_TARGET gstreamer-1.0 gstreamer-app-1.0)
        if(GSTREAMER_APP_FOUND)
            target_link_libraries(QuesterPlayer PRIVATE PkgConfig::GSTREAMER_APP)
            target_compile_definitions(QuesterPlayer PRIVATE QUESTER_USE_GSTREAMER_ANALYZER)
        endif()
    endif()
endif()



# =============================================================================
# QUESTER MODELS (QML Models: Track, Album, Artist, Queue, Playlist, FileSystem)
# =============================================================================
# Models are now compiled directly into the main executable to avoid QML plugin issues
# add_library(QuesterModels SHARED
#     src/models/qtrackmodel.cpp
#     src/models/qalbummodel.cpp
#     src/models/qartistmodel.cpp
#     src/models/qqueuemodel.cpp
#     src/models/qplaylistmodel.cpp
# # )

# =============================================================================
# MAIN EXECUTABLE
# =============================================================================
qt_add_executable(quester
    src/main.cpp
    src/audiovisualizer.cpp
    src/audiovisualizer.h
    src/audiovisualizer_fft.cpp
    src/audiovisualizer_fft.h
    src/statistics.cpp
    src/statistics.h
    src/models/qtrackmodel.cpp
    src/models/qalbummodel.cpp
    src/models/qartistmodel.cpp
    src/models/qqueuemodel.cpp
    src/models/qplaylistmodel.cpp
    src/settingswrapper.cpp
    src/settingswrapper.h
    src/theming/icontint.cpp
    src/theming/icontint.h
    src/theming/materialpalette.cpp
    src/theming/materialpalette.h
    src/theming/systemtheme.cpp
    src/theming/systemtheme.h
    src/theming/systemtheme_platform.h
    src/theming/systemtheme_watcher.h
    src/platform/androidwindow.h
    ${quester_resources}
)

# System theme source: JNI reader of the phone's wallpaper/night mode on
# Android, a stub everywhere else.
if(ANDROID)
    target_sources(quester PRIVATE
        src/theming/systemtheme_android.cpp
        src/platform/androidwindow_android.cpp
        src/audiovisualizer_android.cpp)
    # Breeze icon theme + Material Symbols font ship as APK assets under
    # android/assets (androiddeployqt copies package-source assets/ into the
    # APK). The tree comes from the pinned vendor/breeze-icons submodule, with
    # the committed tarball as fallback (see android/extract-assets.sh;
    # android/assets/icons is gitignored).
    execute_process(COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/android/extract-assets.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/android"
        RESULT_VARIABLE extract_assets_result)
    if(NOT extract_assets_result EQUAL 0)
        message(WARNING "android/extract-assets.sh failed (${extract_assets_result}) — breeze icons may be missing from the APK")
    endif()
else()
    target_sources(quester PRIVATE src/platform/androidwindow_stub.cpp)
endif()

# System appearance source (light/dark + accent): the phone's night mode on
# Android (already in systemtheme_android.cpp above), PureDarwin/macOS global
# preferences on Apple, the freedesktop settings portal on Linux, and a
# "no opinion" stub on Windows.
if(ANDROID)
elseif(APPLE)
    target_sources(quester PRIVATE src/theming/systemtheme_apple.cpp)
    # CFPreferences lives in CoreFoundation, which is not part of libc++.
    find_library(COREFOUNDATION_LIBRARY CoreFoundation)
    if(COREFOUNDATION_LIBRARY)
        target_link_libraries(quester PRIVATE ${COREFOUNDATION_LIBRARY})
    endif()
elseif(UNIX)
    target_sources(quester PRIVATE src/theming/systemtheme_linux.cpp)
else()
    target_sources(quester PRIVATE src/theming/systemtheme_stub.cpp)
endif()

# Bundled icon theme (see tools/make-symbolic-theme.py, which generates it from the
# pinned vendor/breeze-icons submodule).  QIconLoader needs real files - a theme
# packed into the .qrc is not found, measured with a probe - so it ships as a
# directory: installed next to the binary, into the .app bundle, into the APK
# assets, and named at compile time so a build tree works without installing.
set(QUESTER_ICON_THEME "quester-symbolic")
set(QUESTER_ICON_THEME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/${QUESTER_ICON_THEME}")
if(NOT EXISTS "${QUESTER_ICON_THEME_DIR}/index.theme")
    message(WARNING
        "resources/icons/${QUESTER_ICON_THEME} is missing - run "
        "python3 tools/make-symbolic-theme.py, or the UI comes up without icons on "
        "platforms that have no system icon theme")
endif()
target_compile_definitions(quester PRIVATE
    QUESTER_ICON_THEME="${QUESTER_ICON_THEME}"
    QUESTER_BUNDLED_ICON_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources/icons")

# System tray: desktop only.  KStatusNotifierItem is a Linux-only KF6 frame-
# work (the find_package above is Linux-only too), so Apple/Android use no
# tray rather than failing to compile trayicon.cpp.
if(NOT ANDROID AND NOT APPLE)
    target_sources(quester PRIVATE
        src/trayicon.cpp
        src/trayicon.h
    )
endif()

# D-Bus (desktop Linux only — MPRIS)
if(UNIX AND NOT APPLE AND NOT ANDROID)
    target_sources(quester PRIVATE
        src/dbus.cpp
        src/dbus.h
    )
endif()

target_include_directories(quester PRIVATE
    src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/library
    ${CMAKE_CURRENT_SOURCE_DIR}/src/player
    ${CMAKE_CURRENT_SOURCE_DIR}/src/models
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/gist/src
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/gist/libs/kiss_fft130
)

target_compile_definitions(quester PRIVATE
    "QT_QML_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "APP_DATADIR=\"${CMAKE_INSTALL_FULL_DATADIR}/Quester\""
)

# QML Module
qt_add_qml_module(quester
    URI net.helltop.quester
    VERSION 1.0
    QML_FILES
        qml/main.qml
        qml/MIcon.qml
        qml/VisualizerView.qml
        qml/WrappedView.qml
        qml/SettingsView.qml
        qml/SettingsLibrarySection.qml
        qml/SettingsListenBrainzSection.qml
        qml/SettingsLastfmSection.qml
        qml/SettingsVisualizerSection.qml
        qml/SettingsShuffleSection.qml
        qml/SettingsQueueSection.qml
        qml/SettingsJellyfinSection.qml
    RESOURCE_PREFIX qml
)

# KDE QML modules install outside Qt's own qml directory on Android
# (lib/qml), which androiddeployqt does not scan; without this import path
# qmlimportscanner misses org.kde.kirigami, its plugin is not packaged, and
# main.qml fails to load with "plugin qml_org_kde_kirigami_Kirigamiplugin not
# found". The property feeds qml-import-paths in the deployment settings.
if(ANDROID)
    set_target_properties(quester PROPERTIES
        QT_QML_IMPORT_PATH "${CMAKE_INSTALL_PREFIX}/lib/qml"
        # Custom manifest template (android/AndroidManifest.xml) — adds
        # android:usesCleartextTraffic="true" so the platform MediaPlayer
        # backend can stream from plain-HTTP LAN Jellyfin servers (Android
        # blocks cleartext for targetSdk >= 28 by default; without this the
        # library syncs fine over QNAM sockets but playback fails with
        # "Cleartext HTTP traffic to <host> not permitted").
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android")
endif()

# Link libraries
target_link_libraries(quester PRIVATE
    KF6::Kirigami
    KF6::CoreAddons
    KF6::I18n
    KF6::Notifications
    KF6::WidgetsAddons
    KF6::KIOCore
    KF6::KIOWidgets
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::QmlModels
    Qt6::Network
    Qt6::Multimedia
    Qt6::Widgets
    Qt6::Sql
    Qt6::Concurrent
    Qt6::Xml
    Qt6::OpenGL
    Gist
    QuesterLibrary
    QuesterPlayer
)

# Desktop-Linux-only: MPRIS (D-Bus) and the system-tray icon
if(UNIX AND NOT APPLE AND NOT ANDROID)
    target_link_libraries(quester PRIVATE
        KF6::DBusAddons
        KF6::StatusNotifierItem
        Qt6::DBus
    )
endif()

# Platform-specific
if(UNIX AND NOT APPLE AND NOT ANDROID)
    target_link_libraries(quester PRIVATE
        PkgConfig::LIBPULSE_SIMPLE
        PkgConfig::PULSEAUDIO
        PkgConfig::PIPEWIRE
        PkgConfig::SPA
    )
elseif(APPLE)
    target_link_libraries(quester PRIVATE
        "-framework AudioToolbox"
        "-framework CoreAudio"
        "-framework Accelerate"
    )
endif()

if(TARGET PkgConfig::LIBUNWIND)
    message(STATUS "Using libunwind for crash backtraces")
    target_link_libraries(quester PRIVATE PkgConfig::LIBUNWIND)
    target_compile_definitions(quester PRIVATE QUESTER_USE_LIBUNWIND)
endif()

if(TARGET PkgConfig::LIBAV)
    message(STATUS "Using libav for the visualizer's decoded-audio source")
    target_link_libraries(quester PRIVATE PkgConfig::LIBAV)
    target_compile_definitions(quester PRIVATE QUESTER_HAVE_LIBAV)
endif()

# =============================================================================
# KIRIGAMI PLUGIN ALIASES (for Qt6 qml plugin detection)
# =============================================================================
macro(create_kirigami_plugin_alias plugin_name target_base)
    set(target_name "${target_base}${plugin_name}")
    if(NOT TARGET ${target_name})
        if(TARGET ${target_base})
            get_target_property(_aliased ${target_base} ALIASED_TARGET)
            if(_aliased)
                add_library(${target_name} ALIAS ${_aliased})
            else()
                add_library(${target_name} ALIAS ${target_base})
            endif()
        endif()
    endif()
endmacro()

create_kirigami_plugin_alias(Kirigamiplugin KF6::Kirigami)
create_kirigami_plugin_alias(KirigamiPrivateplugin KF6KirigamiPrivate)
create_kirigami_plugin_alias(KirigamiPolyfillplugin KF6KirigamiPolyfill)
create_kirigami_plugin_alias(KirigamiPlatformplugin KF6::KirigamiPlatform)
create_kirigami_plugin_alias(KirigamiDialogsplugin KF6KirigamiDialogs)
create_kirigami_plugin_alias(KirigamiLayoutsplugin KF6KirigamiLayouts)
create_kirigami_plugin_alias(KirigamiLayoutsPrivateplugin KF6KirigamiLayoutsPrivate)

# Qt Quick Controls 2 Desktop Style
find_package(Qt6 QUIET COMPONENTS QuickPrivate)
if(Qt6QuickPrivate_FOUND)
    if(NOT TARGET qqc2desktopstyleplugin AND TARGET Qt6::QuickPrivate)
        add_library(qqc2desktopstyleplugin ALIAS Qt6::QuickPrivate)
    endif()
endif()

# =============================================================================
# INSTALLATION
# =============================================================================
if(ANDROID)
    # Android installation: the executable target is a module library
    # (libquester_<abi>.so) that androiddeployqt packages into the APK.
    # NOTE: KDE_INSTALL_* vars are undefined here (KDEInstallDirs is
    # desktop-Linux only), so destinations are literal.
    install(TARGETS quester
        LIBRARY DESTINATION bin
    )
elseif(NOT APPLE)
    # Linux installation
    install(TARGETS quester QuesterPlayer QuesterLibrary
        RUNTIME DESTINATION ${KDE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${KDE_INSTALL_LIBDIR}
    )

    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/resources/Quester.svg
        DESTINATION ${KDE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps
        RENAME quester.svg
    )

    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/resources/quester.desktop
        DESTINATION ${KDE_INSTALL_APPDIR}
    )

    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/presets/visualizerGradients/
        DESTINATION ${KDE_INSTALL_DATADIR}/Quester/presets
    )

    install(DIRECTORY ${QUESTER_ICON_THEME_DIR}
        DESTINATION ${KDE_INSTALL_DATAROOTDIR}/icons
    )

    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/presets/visualizerGradients/
        DESTINATION /etc/xdg/Quester/presets
    )
elseif(APPLE)
    # macOS installation
    set_target_properties(quester PROPERTIES
        MACOSX_BUNDLE YES
        MACOSX_BUNDLE_BUNDLE_NAME "Quester"
        MACOSX_BUNDLE_GUI_IDENTIFIER "net.helltop.quester"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/MacOSXBundleInfo.plist.in"
        # The app's shared libraries ship inside the bundle (see install below)
        INSTALL_RPATH "@executable_path/../Frameworks"
    )

    # CFBundleIconFile names Contents/Resources/Quester.icns; ship a real one.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/Quester.icns")
        set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/resources/Quester.icns"
            PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_sources(quester PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/resources/Quester.icns")
    endif()

    # The shared libraries must resolve their own @rpath dependencies relative
    # to the bundle, and must be installed into it; without this the deployed
    # .app references @rpath/libQuester*.dylib that exists nowhere
    set_target_properties(QuesterPlayer QuesterLibrary PROPERTIES
        INSTALL_RPATH "@executable_path/../Frameworks"
    )

    set(MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
    set(MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})

    install(TARGETS quester
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )

    install(TARGETS QuesterPlayer QuesterLibrary
        LIBRARY DESTINATION Quester.app/Contents/Frameworks
    )

    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/presets/visualizerGradients/
        DESTINATION ${CMAKE_INSTALL_PREFIX}/Quester.app/Contents/Resources/presets
    )

    # main.cpp adds Contents/Resources/icons to the theme search path, so the
    # bundled theme has to be inside the bundle: PureDarwin has no system icon
    # theme, and without this the chrome comes up without glyphs.
    install(DIRECTORY ${QUESTER_ICON_THEME_DIR}
        DESTINATION ${CMAKE_INSTALL_PREFIX}/Quester.app/Contents/Resources/icons
    )

    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/resources/Quester.icns)
        install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/resources/Quester.icns
            DESTINATION ${CMAKE_INSTALL_PREFIX}/Quester.app/Contents/Resources
        )
    else()
        install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/resources/Quester512.png
            DESTINATION ${CMAKE_INSTALL_PREFIX}/Quester.app/Contents/Resources
            RENAME Quester.icns
        )
    endif()
endif()