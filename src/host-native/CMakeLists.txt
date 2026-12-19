cmake_minimum_required(VERSION 3.26)
project(RAMBlockCacheHostNative VERSION 11.0.300 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "RAMBlockCacheHostNative targets Windows 10 22H2 / Windows 11 (x64/ARM64).")
endif()

add_definitions(-DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN)

set(WEBVIEW2_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2" CACHE PATH "Path to Microsoft.Web.WebView2 SDK")

add_executable(RAMBlockCacheHost WIN32
    src/main.cpp
    src/dcomp_compositor.cpp
    src/desktop_capture.cpp
    src/hdr_calibration.cpp
    src/glass_renderer.cpp
    src/spring_solver.cpp
    src/webview_host.cpp
    src/driver_bridge_client.cpp
    src/app.rc
)

target_include_directories(RAMBlockCacheHost PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

set(WEBVIEW2_INCLUDE_DIR "${WEBVIEW2_SDK_DIR}/build/native/include")
if(NOT EXISTS "${WEBVIEW2_INCLUDE_DIR}/WebView2.h")
    message(FATAL_ERROR "WebView2 SDK headers missing. Set WEBVIEW2_SDK_DIR to the extracted Microsoft.Web.WebView2 package.")
endif()
target_include_directories(RAMBlockCacheHost PRIVATE "${WEBVIEW2_INCLUDE_DIR}")

if(CMAKE_VS_PLATFORM_NAME STREQUAL "ARM64" OR
   (NOT CMAKE_VS_PLATFORM_NAME AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$"))
    set(WEBVIEW2_ARCH arm64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(WEBVIEW2_ARCH x64)
else()
    set(WEBVIEW2_ARCH x86)
endif()
set(WEBVIEW2_LOADER_DIR "${WEBVIEW2_SDK_DIR}/build/native/${WEBVIEW2_ARCH}")
if(EXISTS "${WEBVIEW2_LOADER_DIR}/WebView2LoaderStatic.lib")
    target_compile_definitions(RAMBlockCacheHost PRIVATE RBC_WEBVIEW2_STATIC_LOADER=1)
    target_link_libraries(RAMBlockCacheHost PRIVATE "${WEBVIEW2_LOADER_DIR}/WebView2LoaderStatic.lib" advapi32 psapi version)
elseif(EXISTS "${WEBVIEW2_LOADER_DIR}/WebView2Loader.dll")
    add_custom_command(TARGET RAMBlockCacheHost POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_LOADER_DIR}/WebView2Loader.dll" "$<TARGET_FILE_DIR:RAMBlockCacheHost>"
        VERBATIM
    )
endif()

target_link_libraries(RAMBlockCacheHost PRIVATE
    d3d11
    dxgi
    dcomp
    dwmapi
    d3dcompiler
    winhttp
    shell32
    user32
    gdi32
    ole32
    shcore
)

if(MSVC)
    target_compile_options(RAMBlockCacheHost PRIVATE /W4 /permissive- /EHsc /utf-8 /O2 /GS /guard:cf /SDL)
    target_link_options(RAMBlockCacheHost PRIVATE /MANIFESTUAC:"level='asInvoker' uiAccess='false'" /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /GUARD:CF /CETCOMPAT)
endif()

find_program(FXC_EXECUTABLE fxc.exe HINTS
    "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64"
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64"
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64"
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.19041.0/x64"
)

if(FXC_EXECUTABLE)
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shaders")
    set(SHADER_TARGETS
        "blur_lds_1d.hlsl|CSMain|cs_5_0|blur_lds_1d.cso|"
        "dual_kawase.hlsl|PSDown|ps_5_0|dual_kawase_down.cso|"
        "dual_kawase.hlsl|PSUp|ps_5_0|dual_kawase_up.cso|"
        "wave_sim.hlsl|CSMain|cs_5_0|wave_sim.cso|"
        "apca_reduce.hlsl|CSMain|cs_5_0|apca_reduce.cso|"
        "liquid_glass.hlsl|VSMain|vs_5_0|liquid_glass_vs.cso|"
        "liquid_glass.hlsl|PSMain|ps_5_0|liquid_glass_standard_ps.cso|"
        "liquid_glass.hlsl|PSMain|ps_5_0|liquid_glass_premium_ps.cso|-DENABLE_DISPERSION=1"
    )
    foreach(ITEM ${SHADER_TARGETS})
        string(REPLACE "|" ";" PARTS ${ITEM})
        list(GET PARTS 0 SRC_FILE)
        list(GET PARTS 1 ENTRY)
        list(GET PARTS 2 PROFILE)
        list(GET PARTS 3 OUT_FILE)
        list(GET PARTS 4 DEFINE_FLAG)
        add_custom_command(
            OUTPUT "${CMAKE_BINARY_DIR}/shaders/${OUT_FILE}"
            COMMAND "${FXC_EXECUTABLE}" /nologo /T ${PROFILE} /E ${ENTRY} ${DEFINE_FLAG}
                    /Fo "${CMAKE_BINARY_DIR}/shaders/${OUT_FILE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SRC_FILE}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SRC_FILE}"
            COMMENT "Compiling HLSL ${SRC_FILE} (${ENTRY} -> ${OUT_FILE})"
        )
        list(APPEND COMPILED_SHADERS "${CMAKE_BINARY_DIR}/shaders/${OUT_FILE}")
    endforeach()
    add_custom_target(CompileGlassShaders ALL DEPENDS ${COMPILED_SHADERS})
    add_dependencies(RAMBlockCacheHost CompileGlassShaders)
    add_custom_command(TARGET RAMBlockCacheHost POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_BINARY_DIR}/shaders" "$<TARGET_FILE_DIR:RAMBlockCacheHost>/shaders"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "$<TARGET_FILE_DIR:RAMBlockCacheHost>/shaders_src"
    )
endif()
