cmake_minimum_required(VERSION 3.20)
project(TsuicamKit CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# CRT を静的にリンクする。DLL に Visual C++ 再頒布可能パッケージは要らない
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Spout2（BSD-2）。版を固定する。ソースだけを使い、TsuicamKit.dll に組み込む
include(FetchContent)
FetchContent_Declare(spout2
    GIT_REPOSITORY https://github.com/leadedge/Spout2.git
    GIT_TAG 2bd42d21cd1825b2fd61224d914c555e59545ab5
    GIT_SHALLOW FALSE
    SOURCE_SUBDIR _no_cmake)  # Spout 自身のビルドはしない
FetchContent_MakeAvailable(spout2)
set(SPOUT_DIR ${spout2_SOURCE_DIR}/SPOUTSDK/SpoutGL)

add_library(TsuicamKit SHARED
    src/tsuicam_kit.cpp
    src/tak_d3d11.cpp
    src/tak_d3d12.cpp
    ${spout2_SOURCE_DIR}/SPOUTSDK/SpoutDirectX/SpoutDX/SpoutDX.cpp
    ${SPOUT_DIR}/Spout.cpp
    ${SPOUT_DIR}/SpoutCopy.cpp
    ${SPOUT_DIR}/SpoutDirectX.cpp
    ${SPOUT_DIR}/SpoutFrameCount.cpp
    ${SPOUT_DIR}/SpoutGL.cpp
    ${SPOUT_DIR}/SpoutGLextensions.cpp
    ${SPOUT_DIR}/SpoutSenderNames.cpp
    ${SPOUT_DIR}/SpoutSharedMemory.cpp
    ${SPOUT_DIR}/SpoutUtils.cpp
)
target_include_directories(TsuicamKit PRIVATE include ${SPOUT_DIR} ${spout2_SOURCE_DIR}/SPOUTSDK/SpoutDirectX/SpoutDX)
target_compile_definitions(TsuicamKit PRIVATE SPOUT_BUILD_STATIC _CRT_SECURE_NO_WARNINGS)
target_link_libraries(TsuicamKit PRIVATE
    ws2_32 opengl32 d3d11 dxgi d3d9 winmm version shlwapi comctl32 advapi32 shell32 ole32 user32 gdi32)
if (MINGW)
    target_compile_options(TsuicamKit PRIVATE -mssse3)
    target_link_options(TsuicamKit PRIVATE -static -static-libgcc -static-libstdc++)
endif()
set_target_properties(TsuicamKit PROPERTIES PREFIX "" OUTPUT_NAME "TsuicamKit")
