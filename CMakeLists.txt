cmake_minimum_required(VERSION 3.21)
project(TitanBoost VERSION 1.9.1 LANGUAGES CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "TITAN BOOST wird mit MSVC fuer Windows x64 gebaut.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
option(TITAN_BUILD_TESTS "Unit-Tests bauen" ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Sql Concurrent)

add_library(titan_options INTERFACE)
target_compile_options(titan_options INTERFACE /W4 /utf-8 /permissive- /Zc:__cplusplus /EHsc
  $<$<CONFIG:Release>:/guard:cf>)
target_link_options(titan_options INTERFACE /DYNAMICBASE /NXCOMPAT $<$<CONFIG:Release>:/guard:cf>)
target_compile_definitions(titan_options INTERFACE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A00000A
  TITAN_VERSION="${PROJECT_VERSION}")
target_include_directories(titan_options INTERFACE "${CMAKE_SOURCE_DIR}/include")

# Systemlogik ohne jede Widget-Abhaengigkeit
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS
  src/core/*.cpp src/platform/*.cpp src/monitoring/*.cpp src/optimization/*.cpp src/benchmark/*.cpp
  include/titan/core/*.h include/titan/platform/*.h include/titan/monitoring/*.h
  include/titan/optimization/*.h include/titan/benchmark/*.h)
add_library(titan_core STATIC ${CORE_SOURCES})
target_link_libraries(titan_core PUBLIC titan_options Qt6::Core Qt6::Sql Qt6::Concurrent
  pdh dxgi iphlpapi ws2_32 dnsapi winhttp bcrypt crypt32 wbemuuid taskschd ole32 oleaut32 advapi32 shell32 version
  powrprof psapi tdh wevtapi gdi32 user32 shlwapi)

# GitHub-Projekt "Name/Projekt", in dessen Releases die Updates liegen. Leer schaltet Updates ab.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS installer/update-repo.txt)
file(STRINGS installer/update-repo.txt TITAN_UPDATE_REPO LIMIT_COUNT 1)
set_source_files_properties(src/core/Updater.cpp PROPERTIES COMPILE_DEFINITIONS TITAN_UPDATE_REPO="${TITAN_UPDATE_REPO}")
target_include_directories(titan_core PRIVATE resources)

target_precompile_headers(titan_core PRIVATE <windows.h> <objbase.h> <QObject> <QString> <QStringList>
  <QList> <QHash> <QJsonObject> <QtConcurrent> <memory> <vector> <optional> <functional>)

file(GLOB UI_SOURCES CONFIGURE_DEPENDS src/ui/*.cpp include/titan/ui/*.h)
add_library(titan_ui STATIC ${UI_SOURCES})
target_link_libraries(titan_ui PUBLIC titan_core Qt6::Gui Qt6::Widgets dwmapi)
qt_add_resources(titan_ui titan_resources PREFIX "/" FILES resources/changelog.txt resources/changelog_en.txt resources/en.txt resources/arrow_light.png resources/check.png resources/arrow.png assets/titanboost.png)
target_precompile_headers(titan_ui PRIVATE <QtWidgets> <QtConcurrent> "${CMAKE_SOURCE_DIR}/include/titan/core/Application.h")

configure_file(resources/version.rc.in "${CMAKE_BINARY_DIR}/version.rc" @ONLY)
add_executable(TitanBoost WIN32 src/main.cpp "${CMAKE_BINARY_DIR}/version.rc" resources/app.manifest)
target_link_libraries(TitanBoost PRIVATE titan_ui)

add_executable(titan_release tools/release_tool.cpp)
target_link_libraries(titan_release PRIVATE titan_core)

if(TITAN_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# Eigenstaendiges Programmverzeichnis: cmake --install build --prefix dist
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
include(InstallRequiredSystemLibraries)
install(TARGETS TitanBoost RUNTIME DESTINATION .)
install(DIRECTORY installer/licenses DESTINATION .)
get_target_property(QMAKE_EXE Qt6::qmake IMPORTED_LOCATION)
get_filename_component(QT_BIN "${QMAKE_EXE}" DIRECTORY)
install(CODE "
  execute_process(COMMAND \"${QT_BIN}/windeployqt.exe\" --release --no-translations
    --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw --no-compiler-runtime --skip-plugin-types tls,networkinformation,generic
    \"\${CMAKE_INSTALL_PREFIX}/TitanBoost.exe\" RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR \"windeployqt fehlgeschlagen: \${rc}\")
  endif()
  foreach(d qsqlodbc qsqlpsql qsqlmimer)
    file(REMOVE \"\${CMAKE_INSTALL_PREFIX}/sqldrivers/\${d}.dll\")
  endforeach()")
