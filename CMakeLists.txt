cmake_minimum_required(VERSION 3.21)
project(m999 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Concurrent Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB m999_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM m999_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(m999_core STATIC ${m999_sources})
target_include_directories(m999_core PUBLIC src)
target_link_libraries(m999_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Concurrent)
target_compile_options(m999_core PUBLIC -Wall -Wextra)

add_executable(m999 src/main.cpp src/resources.qrc)
target_link_libraries(m999 PRIVATE m999_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(m999_tests tests/m999_tests.cpp src/resources.qrc)
target_link_libraries(m999_tests PRIVATE m999_core Qt6::Test)
add_test(NAME m999_tests COMMAND m999_tests)
set_tests_properties(m999_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS m999 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/m999.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/m999.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES share/70-m999.rules DESTINATION ${CMAKE_INSTALL_DATADIR}/m999)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/m999)
