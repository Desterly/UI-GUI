# One program per area, all run by ctest.

add_library(u1-gui-test-support STATIC mock_printer.cpp)
target_include_directories(u1-gui-test-support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(u1-gui-test-support PUBLIC u1-gui-core)
# A stand-in for the Wi-Fi service of the printer.
add_executable(fake-supplicant fake_supplicant.cpp)
target_compile_options(fake-supplicant PRIVATE -Wall -Wextra -Wpedantic)

foreach(suite printer ui units)
    add_executable(test-${suite} test_${suite}.cpp)
    target_link_libraries(test-${suite} PRIVATE u1-gui-test-support)
    target_compile_options(test-${suite} PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME ${suite} COMMAND test-${suite})
endforeach()
target_compile_definitions(test-units PRIVATE FAKE_SUPPLICANT="$<TARGET_FILE:fake-supplicant>")
add_dependencies(test-units fake-supplicant)

# These are parts of a program, not of the library.
target_sources(test-units PRIVATE ../src/app/display.cpp)
target_sources(test-ui PRIVATE ../src/app/gallery.cpp)
