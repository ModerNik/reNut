# Also configurable directly with cmake -S tests -B out/timing, without the SDK or game.
cmake_minimum_required(VERSION 3.25)
project(renut_timing LANGUAGES CXX)

add_executable(renut_physics_tests physics_timing.cpp)
target_compile_features(renut_physics_tests PRIVATE cxx_std_17)
target_include_directories(renut_physics_tests PRIVATE ../src)

add_executable(renut_editor_stick_tests editor_stick.cpp)
target_compile_features(renut_editor_stick_tests PRIVATE cxx_std_17)
target_include_directories(renut_editor_stick_tests PRIVATE ../src)

add_executable(renut_register_masks_tests register_masks.cpp)
target_compile_features(renut_register_masks_tests PRIVATE cxx_std_20)
target_include_directories(renut_register_masks_tests PRIVATE ../src)

add_executable(renut_button_pulses_tests button_pulses.cpp)
target_compile_features(renut_button_pulses_tests PRIVATE cxx_std_17)
target_include_directories(renut_button_pulses_tests PRIVATE ../src)

add_executable(renut_throttle_tests throttle_smoothing.cpp)
target_compile_features(renut_throttle_tests PRIVATE cxx_std_17)
target_include_directories(renut_throttle_tests PRIVATE ../src)

add_executable(renut_frame_rate_tests frame_rate.cpp)
target_compile_features(renut_frame_rate_tests PRIVATE cxx_std_17)
target_include_directories(renut_frame_rate_tests PRIVATE ../src)

if(PROJECT_IS_TOP_LEVEL)
    enable_testing()
    add_test(NAME editor_stick COMMAND renut_editor_stick_tests)
    add_test(NAME register_masks COMMAND renut_register_masks_tests)
    add_test(NAME physics_timing COMMAND renut_physics_tests)
    add_test(NAME button_pulses COMMAND renut_button_pulses_tests)
    add_test(NAME throttle_smoothing COMMAND renut_throttle_tests)
    add_test(NAME frame_rate COMMAND renut_frame_rate_tests)
endif()
