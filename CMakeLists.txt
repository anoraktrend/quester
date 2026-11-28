# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Quester 2 Contributors

cmake_minimum_required(VERSION 3.24)

project(quester2
    VERSION 0.2.0
    DESCRIPTION "Lightweight Kirigami music player for the Plasma desktop"
    LANGUAGES CXX
)

set(QT_MIN_VERSION "6.8")
set(KF_MIN_VERSION "6.10")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    Multimedia
    DBus
    Sql
)

find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    Kirigami
    I18n
    I18nQml
    CoreAddons
    IconThemes
    Config
    ConfigWidgets
)

qt_standard_project_setup(REQUIRES 6.8)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(quester2_sources
    src/audioengine.cpp
    src/browsemodels.cpp
    src/coverartprovider.cpp
    src/librarydatabase.cpp
    src/libraryfilterproxy.cpp
    src/main.cpp
    src/mpris.cpp
    src/playlistmodel.cpp
    src/visualizer.cpp
)

qt_add_executable(quester2 ${quester2_sources})

qt_add_qml_module(quester2
    URI org.kde.quester2
    VERSION 2.0
    SOURCES
        src/audioengine.h
        src/browsemodels.h
        src/coverartprovider.h
        src/librarydatabase.h
        src/libraryfilterproxy.h
        src/mpris.h
        src/playlistmodel.h
        src/visualizer.h
    QML_FILES
        src/qml/AlbumPage.qml
        src/qml/AlbumsPage.qml
        src/qml/ArtistsPage.qml
        src/qml/ArtistsView.qml
        src/qml/AlbumsView.qml
        src/qml/BrowserView.qml
        src/qml/CoverCarousel.qml
        src/qml/CoverFlowView.qml
        src/qml/GridViewMode.qml
        src/qml/Main.qml
        src/qml/LibraryPage.qml
        src/qml/NowPlayingPage.qml
        src/qml/QueueView.qml
        src/qml/TrackDelegate.qml
        src/qml/VisualizerView.qml
        src/qml/WrappedView.qml
)

# The generated QML type registration file includes our headers by basename.
target_include_directories(quester2 PRIVATE src)

target_link_libraries(quester2 PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Multimedia
    Qt6::DBus
    Qt6::Sql
    KF6::Kirigami
    KF6::I18n
    KF6::I18nQml
    KF6::CoreAddons
    KF6::IconThemes
    KF6::Config
    KF6::ConfigWidgets
)

install(TARGETS quester2 ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES org.kde.quester2.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES icons/hicolor/scalable/apps/quester2.svg
        DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
