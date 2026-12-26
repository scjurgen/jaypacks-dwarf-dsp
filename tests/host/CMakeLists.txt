# Host tests: a minimal LV2 host (Lv2Host.h) loads every built bundle from <build>/lv2 with
# dlopen and runs the generic tests, plus plugin-specific integration tests. Every
# *_test.cpp here is part of the single host_tests executable.

file(
    GLOB HOST_TEST_SOURCES
    CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp
)

add_executable(host_tests ${HOST_TEST_SOURCES})
target_include_directories(
    host_tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR} ${CMAKE_BINARY_DIR}
)
target_include_directories(
    host_tests
    SYSTEM
    PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
)
target_compile_definitions(host_tests PRIVATE JP_LV2_DIR="${JP_LV2_DIR}")
target_link_libraries(host_tests PRIVATE GTest::gtest_main ${CMAKE_DL_LIBS})

get_property(plugin_targets GLOBAL PROPERTY JP_PLUGIN_TARGETS)
get_property(script_targets GLOBAL PROPERTY JP_SCRIPT_TARGETS)
add_dependencies(host_tests ${plugin_targets} ${script_targets})

# PRE_TEST: the generic tests are instantiated per bundle found in JP_LV2_DIR, so they are
# listed when ctest runs, not when host_tests links (a new plugin alone does not relink it)
gtest_discover_tests(
    host_tests
    DISCOVERY_TIMEOUT 30
    TEST_PREFIX "host."
    DISCOVERY_MODE PRE_TEST
)

# modgui of every bundle (files, face controls, image sizes); needs only the standard library
if(JP_GRAPHICS)
    find_package(Python3 3.6 REQUIRED COMPONENTS Interpreter)
    add_test(
        NAME host.modgui
        COMMAND
            Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/modgui_check.py
            ${JP_LV2_DIR} --require
    )
endif()

# expected values for the shipahoy device test (tools/device_tests/test_shipahoy.py)
add_executable(
    shipahoy_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/ShipAhoyExpected.cpp
)
target_include_directories(shipahoy_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the dissanova device test (tools/device_tests/test_dissanova.py)
add_executable(
    dissanova_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/DissanovaExpected.cpp
)
target_include_directories(dissanova_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the eigenghost device test (tools/device_tests/test_eigenghost.py)
add_executable(
    eigenghost_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/EigenghostExpected.cpp
)
target_include_directories(eigenghost_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the strangersghost device test (tools/device_tests/test_strangersghost.py)
add_executable(
    strangersghost_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/StrangersGhostExpected.cpp
)
target_include_directories(strangersghost_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the jaystwin device test (tools/device_tests/test_jaystwin.py)
add_executable(
    jaystwin_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysTwinExpected.cpp
)
target_include_directories(jaystwin_expected PRIVATE ${PROJECT_SOURCE_DIR})
# SigGenPedal.h (the signal source of this program) includes the LV2 headers for its MIDI output
target_include_directories(
    jaystwin_expected
    SYSTEM
    PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
)

# expected values for the jaysbman device test (tools/device_tests/test_jaysbman.py)
add_executable(
    jaysbman_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysBmanExpected.cpp
)
target_include_directories(jaysbman_expected PRIVATE ${PROJECT_SOURCE_DIR})
# SigGenPedal.h (the signal source of this program) includes the LV2 headers for its MIDI output
target_include_directories(
    jaysbman_expected
    SYSTEM
    PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
)

# expected values for the jayscomp device test (tools/device_tests/test_jayscomp.py)
add_executable(
    jayscomp_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysCompExpected.cpp
)
target_include_directories(jayscomp_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the jaysvca device test (tools/device_tests/test_jaysvca.py)
add_executable(
    jaysvca_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysVcaExpected.cpp
)
target_include_directories(jaysvca_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the jayswah device test (tools/device_tests/test_jayswah.py)
add_executable(
    jayswah_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysWahExpected.cpp
)
target_include_directories(jayswah_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the device tests of the Jays Twin split (tools/device_tests/test_jaystwinpreamp.py,
# test_jaysspringtank.py, test_jaystwincab.py); SigGenPedal.h (their signal source) includes the LV2 headers
add_executable(
    jaystwinpreamp_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysTwinPreampExpected.cpp
)
add_executable(
    jaysspringtank_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysSpringTankExpected.cpp
)
add_executable(
    jaystwincab_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysTwinCabExpected.cpp
)
foreach(
    expected_tool
    jaystwinpreamp_expected
    jaysspringtank_expected
    jaystwincab_expected
)
    target_include_directories(${expected_tool} PRIVATE ${PROJECT_SOURCE_DIR})
    target_include_directories(
        ${expected_tool}
        SYSTEM
        PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
    )
endforeach()

# expected values for the jayschorus device test (tools/device_tests/test_jayschorus.py)
add_executable(
    jayschorus_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysChorusExpected.cpp
)
target_include_directories(jayschorus_expected PRIVATE ${PROJECT_SOURCE_DIR})
target_include_directories(
    jayschorus_expected
    SYSTEM
    PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
)

# expected values for the device tests of the voice pitch shifters (tools/device_tests/test_jaysbasement.py,
# test_khansvoice.py, test_jaystetrachoir.py); SigGenPedal.h (their signal source) includes the LV2 headers
add_executable(
    jaysbasement_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysBasementExpected.cpp
)
add_executable(
    khansvoice_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/KhansVoiceExpected.cpp
)
add_executable(
    jaystetrachoir_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysTetrachoirExpected.cpp
)
foreach(
    expected_tool
    jaysbasement_expected
    khansvoice_expected
    jaystetrachoir_expected
)
    target_include_directories(${expected_tool} PRIVATE ${PROJECT_SOURCE_DIR})
    target_include_directories(
        ${expected_tool}
        SYSTEM
        PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
    )
    target_link_libraries(${expected_tool} PRIVATE jp_pffft)
endforeach()

# expected values for the morphexsynth device test (tools/device_tests/test_morphexsynth.py)
add_executable(
    morphexsynth_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/MorphexsynthExpected.cpp
)
target_include_directories(morphexsynth_expected PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(morphexsynth_expected PRIVATE jp_scripting)
target_compile_definitions(
    morphexsynth_expected
    PRIVATE JP_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

# expected values for the jaysorgan device test (tools/device_tests/test_jaysorgan.py)
add_executable(
    jaysorgan_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysOrganExpected.cpp
)
target_include_directories(jaysorgan_expected PRIVATE ${PROJECT_SOURCE_DIR})
target_include_directories(
    jaysorgan_expected
    SYSTEM
    PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
)
target_link_libraries(jaysorgan_expected PRIVATE jp_scripting)
target_compile_definitions(
    jaysorgan_expected
    PRIVATE JP_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

# expected values for the chronochroma device test (tools/device_tests/test_chronochroma.py)
add_executable(
    chronochroma_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/ChronochromaExpected.cpp
)
target_include_directories(chronochroma_expected PRIVATE ${PROJECT_SOURCE_DIR})

# expected values for the jayscopycat device test (tools/device_tests/test_jayscopycat.py)
add_executable(
    jayscopycat_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JaysCopycatExpected.cpp
)
target_include_directories(jayscopycat_expected PRIVATE ${PROJECT_SOURCE_DIR})
target_include_directories(
    jayscopycat_expected
    SYSTEM
    PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
)

# expected values for the jplr4 device test (tools/device_tests/test_jplr4.py)
add_executable(
    jplr4_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/JpLr4Expected.cpp
)
target_include_directories(jplr4_expected PRIVATE ${PROJECT_SOURCE_DIR})
target_include_directories(
    jplr4_expected
    SYSTEM
    PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lv2
)

# expected values for the device tests of the rotor plugins (tools/device_tests/test_rotorhorn.py, test_rotordrum.py)
add_executable(
    rotor_expected
    ${CMAKE_CURRENT_SOURCE_DIR}/RotorExpected.cpp
)
target_include_directories(rotor_expected PRIVATE ${PROJECT_SOURCE_DIR})
