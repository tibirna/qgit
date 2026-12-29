#
# see http://qt-project.org/doc/qt-5/cmake-manual.html

# see also http://www.kdab.com/using-cmake-with-qt-5/
# see also http://stackoverflow.com/questions/16245147/unable-to-include-a-ui-form-header-of-qt5-in-cmake
# see also http://www.qtcentre.org/wiki/index.php?title=Compiling_Qt4_apps_with_CMake
#
cmake_minimum_required(VERSION 3.10.2)

project(qgit)
include(GNUInstallDirs)

# As moc files are generated in the binary dir, tell CMake
# to always look for includes there:
set(CMAKE_INCLUDE_CURRENT_DIR ON)

# Instruct CMake to run moc automatically when needed.
set(CMAKE_AUTOMOC ON)

# Select the Qt major version and its dependencies\
set(QT_PACKAGE "Qt6" CACHE STRING "Major Qt version")
set_property(CACHE QT_PACKAGE PROPERTY STRINGS "Qt6" "Qt5" "Qt4")

find_package(QT NAMES ${QT_PACKAGE} REQUIRED)
set(QT Qt${QT_VERSION_MAJOR})
message(STATUS "Using ${QT}")

if (QT_VERSION_MAJOR EQUAL 6)
    set(QT_MIN_VERSION 6.2.4)
    set(QT_MODULES Core Gui Widgets Core5Compat)
    set(QT_LIBRARIES Qt6::Widgets Qt6::Core5Compat)
elseif (QT_VERSION_MAJOR EQUAL 5)
    set(QT_MIN_VERSION 5.11.0)
    set(QT_MODULES Core Gui Widgets)
    set(QT_LIBRARIES Qt5::Widgets)
elseif (QT_MAJOR_VERSION EQUAL 4)
    set(QT_MODULES QtCore QtGui)
    include(${QT_USE_FILE})
endif()

find_package(${QT} ${QT_MIN_VERSION} REQUIRED COMPONENTS ${QT_MODULES})

if (QT_VERSION VERSION_LESS 5.15)
    if (QT_VERSION_MAJOR EQUAL 4)
        macro(qt_wrap_ui)
            qt4_wrap_ui(${ARGN})
        endmacro()
        macro(qt_add_resources)
            qt4_add_resources(${ARGN})
        endmacro()
    elseif(QT_VERSION_MAJOR EQUAL 5)
        macro(qt_wrap_ui)
          qt5_wrap_ui(${ARGN})
        endmacro()
        macro(qt_add_resources)
          qt5_add_resources(${ARGN})
        endmacro()
    endif()
endif()


# Sources
include_directories(
    ${CMAKE_SOURCE_DIR}/src
)

set(CPP_SOURCES
    src/annotate.cpp
    src/cache.cpp
    src/commitimpl.cpp
    src/common.cpp
    src/consoleimpl.cpp
    src/customactionimpl.cpp
    src/dataloader.cpp
    src/domain.cpp
    src/exceptionmanager.cpp
    src/filecontent.cpp
    src/FileHistory.cc
    src/filelist.cpp
    src/fileview.cpp
    src/git.cpp
    src/lanes.cpp
    src/listview.cpp
    src/inputdialog.cpp
    src/mainimpl.cpp
    src/myprocess.cpp
    src/namespace_def.cpp
    src/patchcontent.cpp
    src/patchview.cpp
    src/qgit.cpp
    src/rangeselectimpl.cpp
    src/revdesc.cpp
    src/revsview.cpp
    src/settingsimpl.cpp
    src/smartbrowse.cpp
    src/treeview.cpp
)

set(CPP_HEADERS
    src/annotate.h
    src/cache.h
    src/commitimpl.h
    src/common.h
    src/config.h
    src/consoleimpl.h
    src/customactionimpl.h
    src/dataloader.h
    src/domain.h
    src/exceptionmanager.h
    src/filecontent.h
    src/FileHistory.h
    src/filelist.h
    src/fileview.h
    src/git.h
    src/lanes.h
    src/listview.h
    src/inputdialog.h
    src/mainimpl.h
    src/myprocess.h
    src/patchcontent.h
    src/patchview.h
    src/rangeselectimpl.h
    src/revdesc.h
    src/revsview.h
    src/settingsimpl.h
    src/smartbrowse.h
    src/treeview.h
)

# UIS_HDRS will be used later in add_executable
qt_wrap_ui(UIS_HDRS
    src/commit.ui
    src/console.ui
    src/customaction.ui
    src/fileview.ui
    src/help.ui
    src/mainview.ui
    src/patchview.ui
    src/rangeselect.ui
    src/revsview.ui
    src/settings.ui
)

# and finally an resource file
set(RESOURCE_FILES
    src/icons.qrc
)

# this command will generate rules that will run rcc on all files from SAMPLE_RCS
# in result SAMPLE_RC_SRCS variable will contain paths to files produced by rcc
qt_add_resources(RC_SRCS ${RESOURCE_FILES})

option(QGIT_ENABLE_SNAPSHOT "Enable --snap and SIGUSR1/SIGUSR2 recording" OFF)

add_executable(qgit ${CPP_SOURCES} ${CPP_HEADERS} ${UIS_HDRS} ${RC_SRCS})
if(QGIT_ENABLE_SNAPSHOT)
    if(QT_VERSION VERSION_LESS 5.7.0)
        message(FATAL_ERROR "QGIT_ENABLE_SNAPSHOT requires Qt >= 5.7")
    endif()
    target_sources(qgit PRIVATE src/ctrlsock.h src/ctrlsock.cpp)
    target_compile_features(qgit PRIVATE cxx_std_11)
    target_compile_definitions(qgit PRIVATE QGIT_ENABLE_SNAPSHOT)
endif()
target_link_libraries(qgit ${QT_LIBRARIES})

install(TARGETS qgit DESTINATION bin)

if (UNIX)
    install(FILES src/resources/qgit.png DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/48x48/apps)
    install(FILES src/resources/qgit.svg DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps)
    install(FILES qgit.desktop DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications)
    install(FILES qgit.appdata.xml DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/metainfo)
endif()

# kate: indent-width 4; replace-tabs on;

# notes:
# http://stackoverflow.com/questions/15054117/aligning-qgraphicsitems-to-a-grid-when-dragging-and-dropping
