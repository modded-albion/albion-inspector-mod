find_package(GTest CONFIG REQUIRED)

add_executable(moa_inspector_tests test_InspectorSettings.cpp test_Protocol.cpp test_QueryTable.cpp)
target_link_libraries(moa_inspector_tests PRIVATE moa_inspector_core GTest::gtest_main)
if (WIN32)
  target_sources(moa_inspector_tests PRIVATE test_Server.cpp)
  target_link_libraries(moa_inspector_tests PRIVATE moa_inspector_net)
endif ()
moa_set_warnings(moa_inspector_tests)

include(GoogleTest)
gtest_discover_tests(moa_inspector_tests DISCOVERY_MODE PRE_TEST)
