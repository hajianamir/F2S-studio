cmake_minimum_required(VERSION 3.20)
project(FireProtectionCore VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include_directories(include)
include_directories(third_party)

add_compile_definitions(FIRE_PROTECTION_EXPORTS)

add_library(fire_protection_core SHARED
    src/hydraulics.cpp
    src/fire_alarm.cpp
    src/c_api.cpp
    src/clash_detection.cpp
    src/seismic_bracing.cpp
    src/rule_engine.cpp
    src/pump_curve.cpp
)

enable_testing()

add_executable(test_hydraulics tests/test_hydraulics.cpp)
target_link_libraries(test_hydraulics PRIVATE fire_protection_core)
add_test(NAME TestHydraulics COMMAND test_hydraulics)

add_executable(test_fire_alarm tests/test_fire_alarm.cpp)
target_link_libraries(test_fire_alarm PRIVATE fire_protection_core)
add_test(NAME TestFireAlarm COMMAND test_fire_alarm)

add_executable(test_benchmarks tests/test_benchmarks.cpp)
target_link_libraries(test_benchmarks PRIVATE fire_protection_core)
add_test(NAME TestBenchmarks COMMAND test_benchmarks)

if(ENABLE_COVERAGE)
    target_compile_options(fire_protection_core PRIVATE --coverage -g -O0)
    target_link_options(fire_protection_core PRIVATE --coverage)
endif()

add_executable(test_clash_detection tests/test_clash_detection.cpp)
target_link_libraries(test_clash_detection PRIVATE fire_protection_core)
add_test(NAME TestClashDetection COMMAND test_clash_detection)

add_executable(test_seismic_bracing tests/test_seismic_bracing.cpp)
target_link_libraries(test_seismic_bracing PRIVATE fire_protection_core)
add_test(NAME TestSeismicBracing COMMAND test_seismic_bracing)

add_executable(test_rule_engine tests/test_rule_engine.cpp)
target_link_libraries(test_rule_engine PRIVATE fire_protection_core)
add_test(NAME TestRuleEngine COMMAND test_rule_engine)
set_tests_properties(TestRuleEngine PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

add_executable(test_pump_curve tests/test_pump_curve.cpp)
target_link_libraries(test_pump_curve PRIVATE fire_protection_core)
add_test(NAME TestPumpCurve COMMAND test_pump_curve)

add_executable(test_c_api tests/test_c_api.cpp)
target_link_libraries(test_c_api PRIVATE fire_protection_core)
add_test(NAME TestCApi COMMAND test_c_api)

add_executable(bench_clash_scale tests/bench_clash_scale.cpp)
target_link_libraries(bench_clash_scale PRIVATE fire_protection_core)

add_executable(bench_lbvh_scale tests/bench_lbvh_scale.cpp)
target_link_libraries(bench_lbvh_scale PRIVATE fire_protection_core)