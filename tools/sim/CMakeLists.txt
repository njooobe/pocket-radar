# PC build: simulator and unit tests for the portable core.
#   cmake -S tools/sim -B build && cmake --build build && ctest --test-dir build
cmake_minimum_required(VERSION 3.16)
project(pocket_radar_host CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(PR_CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/components/core)
add_subdirectory(${PR_CORE_DIR} core)

add_executable(pr_sim main.cpp png.cpp)
target_link_libraries(pr_sim PRIVATE pr_core)
target_compile_options(pr_sim PRIVATE -Wall -Wextra)

enable_testing()
file(GLOB PR_TEST_SRCS ${PR_CORE_DIR}/tests/*.cpp)
add_executable(pr_tests ${PR_TEST_SRCS})
target_link_libraries(pr_tests PRIVATE pr_core)
target_compile_options(pr_tests PRIVATE -Wall -Wextra)
add_test(NAME core COMMAND pr_tests)

# Reference encodings of every protocol message, shared with the Android app's
# tests. "pr_vectors --check" fails when the committed file is out of date:
# regenerate it with  ./build/pr_vectors > protocol/test-vectors.json
add_executable(pr_vectors vectors.cpp)
target_link_libraries(pr_vectors PRIVATE pr_core)
target_compile_options(pr_vectors PRIVATE -Wall -Wextra)
add_test(NAME protocol_vectors
         COMMAND pr_vectors --check ${CMAKE_CURRENT_SOURCE_DIR}/../../protocol/test-vectors.json)
