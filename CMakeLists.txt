cmake_minimum_required(VERSION 3.21)

# --- Force-disable CommonLibSSE-NG test/tooling options ---
option(CommonLibSSE_POSH_GENERATION "Generate .posh.d.ts type definition file" OFF)
option(CommonLibSSE_TESTING "Build tests" OFF)
set(CommonLibSSE_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(OuroborosSplitScreen VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# --- Dependencies (vcpkg manifest) ---
find_package(fmt CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_path(RAPIDCSV_INCLUDE_DIRS "rapidcsv.h")

# --- CommonLibSSE-NG (SE 1.5.97 / AE 1.6.x / 1.7.x support) ---
include(FetchContent)
FetchContent_Declare(
    CommonLibSSE
    GIT_REPOSITORY https://github.com/alandtse/CommonLibSSE-NG.git
    GIT_TAG 0e167dd4c3981d586a53953e2c1a608e2c4ccedf
)
FetchContent_MakeAvailable(CommonLibSSE)

# --- Ouroboros Split-Screen SKSE64 Plugin ---
add_library(Ouroboros SHARED
    src/PCH.h
    src/api/ALYSLC_API.h
    src/ui/OuroborosConstellationContours.h
    src/splitcam/OuroborosSplitCamMath.h
    src/splitcam/SplitCompositorDX11.h
    src/splitcam/SplitCompositorDX11.cpp
    src/splitcam/OuroborosLobby.h
    src/splitcam/OuroborosLobby.cpp
    src/splitcam/OuroborosCharCreator.h
    src/splitcam/OuroborosCharCreator.cpp
    src/splitcam/OuroborosAlyslcSkin.h
    src/splitcam/OuroborosAlyslcSkin.cpp
    src/splitcam/OuroborosFollowers.h
    src/splitcam/OuroborosFollowers.cpp
    src/splitcam/SplitSlimUI.h
    src/splitcam/SplitSlimUI.cpp
    src/splitcam/SplitCamMain.cpp
)
set_target_properties(Ouroboros PROPERTIES OUTPUT_NAME "Ouroboros" PDB_NAME "Ouroboros")
target_compile_features(Ouroboros PRIVATE cxx_std_23)
target_compile_options(Ouroboros PRIVATE /utf-8 /Zi)
target_link_options(Ouroboros PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF)
target_precompile_headers(Ouroboros PRIVATE src/PCH.h)
target_include_directories(Ouroboros PRIVATE src)
target_link_libraries(Ouroboros PRIVATE
    CommonLibSSE::CommonLibSSE
    fmt::fmt
    spdlog::spdlog
    imgui::imgui
    d3d11
    d3dcompiler
    windowscodecs
    ole32
)

# --- Engine-free Unit Tests ---
add_executable(OuroborosSplitCamTests tests/OuroborosSplitCamTests.cpp)
target_compile_features(OuroborosSplitCamTests PRIVATE cxx_std_20)
target_include_directories(OuroborosSplitCamTests PRIVATE src)
if(MSVC)
    target_compile_options(OuroborosSplitCamTests PRIVATE /UNDEBUG)
endif()
