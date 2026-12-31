cmake_minimum_required(VERSION 3.21)
project(trackdrop VERSION 0.17.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(PLATFORM_QT_LIBS)
if(UNIX AND NOT APPLE)
  find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
  list(APPEND PLATFORM_QT_LIBS Qt6::DBus)
else()
  find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 Test)
endif()

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB trackdrop_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM trackdrop_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
if(NOT (UNIX AND NOT APPLE))
  list(REMOVE_ITEM trackdrop_sources
    ${CMAKE_SOURCE_DIR}/src/portalfilepicker.cpp
    ${CMAKE_SOURCE_DIR}/src/portalfilepicker.h)
endif()
add_library(trackdrop_core STATIC ${trackdrop_sources})
target_include_directories(trackdrop_core PUBLIC src)
target_link_libraries(trackdrop_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 ${PLATFORM_QT_LIBS})
if(WIN32)
  target_link_libraries(trackdrop_core PUBLIC ole32 shell32 uuid)
endif()
if(MSVC)
  target_compile_options(trackdrop_core PUBLIC /W4)
else()
  target_compile_options(trackdrop_core PUBLIC -Wall -Wextra)
endif()
target_compile_definitions(trackdrop_core PUBLIC
  TRACKDROP_VERSION="${PROJECT_VERSION}"
  TRACKDROP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

if(WIN32)
  add_executable(trackdrop WIN32 src/main.cpp src/resources.qrc share/trackdrop.rc)
  if(MSVC)
    target_link_options(trackdrop PRIVATE /ENTRY:mainCRTStartup)
  endif()
else()
  add_executable(trackdrop src/main.cpp src/resources.qrc)
endif()
target_link_libraries(trackdrop PRIVATE trackdrop_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(trackdrop_tests tests/trackdrop_tests.cpp src/resources.qrc)
target_link_libraries(trackdrop_tests PRIVATE trackdrop_core Qt6::Test)
add_test(NAME trackdrop_tests COMMAND trackdrop_tests)
set_tests_properties(trackdrop_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS trackdrop RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/trackdrop.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/trackdrop.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(DIRECTORY extension DESTINATION ${CMAKE_INSTALL_DATADIR}/trackdrop)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/trackdrop)
