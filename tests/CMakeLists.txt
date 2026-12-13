add_executable(geodrive_tests
    test_geo.cpp
    test_heightfield.cpp
    test_terrain_mesh.cpp
    test_vehicle.cpp
)
target_link_libraries(geodrive_tests PRIVATE geodrive_core geodrive_warnings GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(geodrive_tests)
