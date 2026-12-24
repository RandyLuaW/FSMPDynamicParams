cmake_minimum_required(VERSION 3.21)
project(FSMPDynamicParams LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static CRT to match CommonLibSSE-NG build on this machine
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibSSE CONFIG REQUIRED)

add_library(${PROJECT_NAME} SHARED
    src/main.cpp
    src/OffsetProfile.cpp
    src/XmlAnchor.cpp
    src/ProbeBackend.cpp
    src/Papyrus.cpp
    src/Menu.cpp
)

if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE
        /utf-8
        /W3
    )
endif ()

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    IMGUI_DEFINE_MATH_OPERATORS
    FDP_WITH_MENU=1
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<CONFIG:Debug>,ProgramDatabase,>")

target_link_libraries(${PROJECT_NAME} PRIVATE
    CommonLibSSE::CommonLibSSE
    version
)

if (MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE /PDBALTPATH:%_PDB%)
endif ()

find_package(Threads REQUIRED)

set_target_properties(${PROJECT_NAME} PROPERTIES
    PREFIX ""
    OUTPUT_NAME "FSMPDynamicParams"
)
