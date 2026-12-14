cmake_minimum_required(VERSION 3.20)
project(FastECS VERSION 0.1.0 LANGUAGES CXX)

# Use standard C++ rather than compiler-specific language extensions.
set(CMAKE_CXX_EXTENSIONS OFF)

# The reusable core has no graphics or third-party dependencies.
add_library(ecs STATIC
    src/hello.cpp
    src/entity_manager.cpp
    src/registry.cpp
    src/systems.cpp
)
target_include_directories(ecs PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(ecs PUBLIC cxx_std_20)

add_executable(hello_ecs examples/hello_ecs.cpp)
target_link_libraries(hello_ecs PRIVATE ecs)

add_executable(particles examples/particles.cpp)
target_link_libraries(particles PRIVATE ecs)

option(FASTECS_BUILD_DEMO "Build the SDL3 particle demo" OFF)
if(FASTECS_BUILD_DEMO)
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()

    # Build just the pinned SDL library, privately used by the demo.
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz
        URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
        DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_downloads"
    )
    FetchContent_MakeAvailable(SDL3)

    add_executable(particles_demo examples/particles_demo.cpp)
    target_link_libraries(particles_demo PRIVATE ecs SDL3::SDL3)
endif()
# include(FetchContent)
# if(POLICY CMP0135)
#     cmake_policy(SET CMP0135 NEW)
# endif()

# # Build just the pinned SDL library, privately used by the demo.
# set(SDL_SHARED OFF CACHE BOOL "" FORCE)
# set(SDL_STATIC ON CACHE BOOL "" FORCE)
# set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
# set(SDL_TESTS OFF CACHE BOOL "" FORCE)
# set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
# FetchContent_Declare(SDL3
#     URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz
#     URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
#     DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_downloads"
# )
# FetchContent_MakeAvailable(SDL3)
# add_executable(particles_demo examples/particles_demo.cpp)
# target_link_libraries(particles_demo PRIVATE ecs SDL3::SDL3)
add_executable(layout_benchmark benchmarks/layout_benchmark.cpp)
target_link_libraries(layout_benchmark PRIVATE ecs)

add_executable(ecs_benchmark benchmarks/ecs_benchmark.cpp)
target_link_libraries(ecs_benchmark PRIVATE ecs)

# CTest supplies BUILD_TESTING (ON by default) and enables test registration.
include(CTest)
if(BUILD_TESTING)
    add_test(NAME particle_simulation COMMAND particles)

    add_executable(ecs_tests tests/hello_test.cpp)
    target_link_libraries(ecs_tests PRIVATE ecs)
    add_test(NAME ecs_smoke COMMAND ecs_tests)

    add_executable(ecs_entity_tests tests/entity_manager_test.cpp)
    target_link_libraries(ecs_entity_tests PRIVATE ecs)
    add_test(NAME entity_lifecycle COMMAND ecs_entity_tests)

    add_executable(ecs_component_tests tests/component_storage_test.cpp)
    target_link_libraries(ecs_component_tests PRIVATE ecs)
    add_test(NAME component_storage COMMAND ecs_component_tests)

    add_executable(ecs_sparse_tests tests/sparse_set_test.cpp)
    target_link_libraries(ecs_sparse_tests PRIVATE ecs)
    add_test(NAME sparse_set_lookup COMMAND ecs_sparse_tests)

    add_executable(ecs_registry_tests tests/registry_test.cpp)
    target_link_libraries(ecs_registry_tests PRIVATE ecs)
    add_test(NAME registry_lifecycle COMMAND ecs_registry_tests)

    add_executable(ecs_query_tests tests/query_test.cpp)
    target_link_libraries(ecs_query_tests PRIVATE ecs)
    add_test(NAME component_queries COMMAND ecs_query_tests)

    add_executable(ecs_system_tests tests/systems_test.cpp)
    target_link_libraries(ecs_system_tests PRIVATE ecs)
    add_test(NAME system_updates COMMAND ecs_system_tests)

    # Keep allocation failure injection isolated from the other test programs.
    add_executable(ecs_allocation_tests tests/entity_allocation_test.cpp)
    target_link_libraries(ecs_allocation_tests PRIVATE ecs)
    add_test(NAME entity_allocation_rollback COMMAND ecs_allocation_tests)
endif()

# Apply warnings to our own targets, without imposing them on future clients.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    foreach(target IN ITEMS
        ecs hello_ecs particles particles_demo layout_benchmark ecs_benchmark
        ecs_tests ecs_entity_tests ecs_component_tests ecs_sparse_tests
        ecs_registry_tests ecs_query_tests ecs_system_tests ecs_allocation_tests
    )
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    endforeach()
endif()
