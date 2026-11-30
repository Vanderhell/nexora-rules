# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.16)
project(nexora-rules VERSION 0.1.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(NEXORA_BUILD_TESTS "Build selected deterministic regression tests" OFF)
option(NEXORA_BUILD_EXAMPLES "Build the examples" OFF)
option(NEXORA_BUILD_BENCHMARKS "Build benchmarks (not run by default)" OFF)
option(NEXORA_BUILD_RESEARCH "Build historical experimental components and campaigns" OFF)

add_library(nexora_rules
  src/constraint_engine.c
)
add_library(nexora::rules ALIAS nexora_rules)
add_library(constraint_engine ALIAS nexora_rules)
set_target_properties(nexora_rules PROPERTIES EXPORT_NAME rules INTERFACE_NEXORA_LICENSE "Apache-2.0")
target_include_directories(nexora_rules
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(nexora_rules PUBLIC c_std_11)
if(MSVC)
  target_compile_options(nexora_rules PRIVATE /W4 /WX)
else()
  target_compile_options(nexora_rules PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(NEXORA_BUILD_TESTS)
  include(CTest)
  if(BUILD_TESTING)
    add_executable(nexora_rules_test_test_constraint_engine tests/test_constraint_engine.c tests/reference_counter.c)
    target_link_libraries(nexora_rules_test_test_constraint_engine PRIVATE nexora_rules)
    if(MSVC)
      target_compile_options(nexora_rules_test_test_constraint_engine PRIVATE /UNDEBUG /W4 /WX)
    else()
      target_compile_options(nexora_rules_test_test_constraint_engine PRIVATE -UNDEBUG -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME nexora_rules_test_constraint_engine COMMAND nexora_rules_test_test_constraint_engine)
  endif()
endif()

if(NEXORA_BUILD_EXAMPLES)
  foreach(example minimal application_fixed_memory)
    add_executable(nexora_rules_example_${example} examples/${example}.c)
    target_link_libraries(nexora_rules_example_${example} PRIVATE nexora_rules)
  endforeach()
  if(NEXORA_BUILD_TESTS AND BUILD_TESTING)
    add_test(NAME nexora_rules_example_minimal COMMAND nexora_rules_example_minimal)
    add_test(NAME nexora_rules_example_application COMMAND nexora_rules_example_application_fixed_memory)
  endif()
endif()

if(NEXORA_BUILD_BENCHMARKS)
  add_executable(nexora_rules_benchmark bench/bench_constraint_engine.c)
  target_link_libraries(nexora_rules_benchmark PRIVATE nexora_rules)
endif()

if(NEXORA_BUILD_RESEARCH)
  add_executable(nexora_rules_random_campaign tests/random_campaign.c tests/reference_counter.c)
  add_executable(nexora_rules_statistical_campaign tests/statistical_campaign.c)
  foreach(t nexora_rules_random_campaign nexora_rules_statistical_campaign)
    target_link_libraries(${t} PRIVATE nexora_rules)
  endforeach()
endif()

install(TARGETS nexora_rules
  EXPORT NEXORArulesTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT NEXORArulesTargets
  FILE nexora-rulesTargets.cmake
  NAMESPACE nexora::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nexora-rules
)
configure_package_config_file(
  cmake/nexora-rulesConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-rulesConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nexora-rules
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-rulesConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-rulesConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-rulesConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nexora-rules
)
