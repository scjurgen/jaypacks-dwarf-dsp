# PFFFT (marton78/pffft, commit 9ae907a, docs/references.md), the float transforms only, compiled as C into a static
# library. Nothing of it is modified.
add_library(jp_pffft STATIC pffft.c pffft_common.c)
set_target_properties(jp_pffft PROPERTIES C_STANDARD 99 C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(jp_pffft SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# not ours to clean up: no warnings
target_compile_options(jp_pffft PRIVATE -w)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    target_compile_definitions(jp_pffft PRIVATE PFFFT_ENABLE_NEON)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(jp_pffft PUBLIC m)
endif()
