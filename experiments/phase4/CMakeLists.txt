cmake_minimum_required(VERSION 3.16)
project(ce006_phase4 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4 /WX)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Werror)
endif()

enable_testing()
add_executable(phase4_contract_test contract_test.c ../phase3/phase3.c)
target_include_directories(phase4_contract_test PRIVATE ../phase3)
add_test(NAME phase4_contract COMMAND phase4_contract_test)

add_executable(phase4_campaign robust_campaign.c ../phase3/phase3.c)
target_include_directories(phase4_campaign PRIVATE ../phase3)
if(NOT MSVC)
  target_link_libraries(phase4_campaign PRIVATE m)
endif()
add_test(NAME phase4_robust_campaign COMMAND phase4_campaign)
