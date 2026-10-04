# FastECS

A learning project for modern C++ and performance engineering. The current
milestone is Day 1: a C++20 core library, a small executable, and CTest tests.
Basic entity creation, liveness checks, and destruction are implemented and
tested. IDs are not recycled in this Day 1 implementation; generational handles
are planned for Day 2.

The documentation lives in `FastECS_docs_revised/`. Follow `START_HERE.md`'s reading
order; `ARCHITECTURE.md` defines API semantics, the detailed 20-day plan defines
implementation order, and `AGENT.md` describes the mentoring approach.

## Toolchain

Observed on 2026-10-03 on ARM64 macOS:

| Tool | Installed version |
| --- | --- |
| Apple Clang | 21.0.0 (clang-2100.3.34.2) |
| CMake | 4.3.2 |
| Ninja | 1.13.2 |
| Git | 2.54.0 (Apple Git-157) |

The project requires CMake 3.20 or newer and a C++20-capable compiler. These are
the observed local tool versions, not exact version requirements for other
machines. There are no third-party C++ dependencies in this setup.

Ninja was installed with Homebrew:

```sh
brew install ninja
```

## How the build works

```text
CMakeLists.txt --CMake configures--> build/debug/build.ninja
                                      |
                                Ninja runs Clang
                                      |
                libecs.a + hello_ecs + two test programs
                                              |
                                         CTest runs tests
```

- **Clang** compiles C++ source files into object files and links executables.
- **CMake** reads our build description, finds the compiler, and generates the
  instructions for the selected build tool. It does not compile C++ itself.
- **Ninja** executes those instructions. It tracks dependencies so changing one
  source file usually rebuilds only that file and affected targets.
- **CTest** runs registered tests. A test exits with 0 to pass, or a nonzero
  status to fail. CTest ships with CMake.

A **target** is something CMake can build. This project has four:

| Target | Kind | Sources | Purpose |
| --- | --- | --- | --- |
| `ecs` | Static library | `src/hello.cpp`, `src/entity_manager.cpp` | Reusable core code, archived as `libecs.a` |
| `hello_ecs` | Executable | `examples/hello_ecs.cpp` | Calls the library and prints `hello ECS` |
| `ecs_tests` | Executable | `tests/hello_test.cpp` | Checks the library result |
| `ecs_entity_tests` | Executable | `tests/entity_manager_test.cpp` | Checks creation, liveness, destruction, and Day 1 non-reuse |

All three executables link against `ecs`; the library itself has no `main()`.

## Understanding CMakeLists.txt

- `cmake_minimum_required` sets the oldest supported CMake version.
- `project(... LANGUAGES CXX)` names the project and enables C++ compiler checks.
  `CXX` is CMake's name for C++.
- `CMAKE_CXX_EXTENSIONS OFF` selects standard language mode instead of GNU
  language extensions.
- `add_library(ecs STATIC ...)` compiles core code into a static archive. The
  linker pulls needed code from this archive into each executable.
- `target_include_directories(ecs PUBLIC .../include)` makes headers available
  to both the library and targets that link it. Thus `<ecs/hello.hpp>` resolves
  to `include/ecs/hello.hpp`; no machine-specific path goes in C++ source.
- `target_compile_features(ecs PUBLIC cxx_std_20)` requires at least C++20 for
  the library and its clients. With this compiler, the build uses `-std=c++20`.
- `add_executable` creates a program with its own `main()`.
- `target_link_libraries(... PRIVATE ecs)` links that executable to the core and
  inherits the core's public include directory and language requirement.
- `include(CTest)` enables testing by default through `BUILD_TESTING`.
  `add_test` registers `ecs_tests` under the test name `ecs_smoke`.
- `target_compile_options(... PRIVATE ...)` enables `-Wall -Wextra -Wpedantic`
  on our Clang/GCC targets. Warnings help detect suspicious code.

`PUBLIC` means a requirement applies to the target itself and is passed to its
clients. `PRIVATE` means it belongs to this target and is not exported as a
requirement for downstream clients.

## Build and run

Run these commands from the repository root:

```sh
cmake -S . -B build/debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug
./build/debug/hello_ecs
ctest --test-dir build/debug --output-on-failure
```

The first command **configures** the project: `-S .` selects the source directory,
`-B build/debug` selects the generated build directory, `-G Ninja` chooses the
build tool, and `Debug` requests a configuration suitable for debugging.

The second command **builds** it. CMake invokes Ninja, which invokes the compiler
and linker. After editing C++ files, repeat the build and test commands. Ninja
also arranges for CMake to rerun when `CMakeLists.txt` changes.

The third command runs the example. Expect `hello ECS`. The fourth runs both tests;
see the current verification status below. `--output-on-failure` shows the test program's output
when it fails. A passing smoke test verifies the library can be called by a
separate executable; entity lifecycle behavior needs additional tests later.

To see compiler commands or build one target:

```sh
cmake --build build/debug --verbose
cmake --build build/debug --target ecs_tests
```

`ninja -C build/debug` is a direct alternative to `cmake --build build/debug`.
Use the CMake form in normal instructions because it works with other generators
too. The generator is fixed for an existing build directory; use a fresh build
directory if you change it.

## Separate Release and sanitizer builds

```sh
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release
ctest --test-dir build/release --output-on-failure
```

Release enables optimizations and normally disables `assert`. The smoke test uses
an explicit failure check so it remains effective in both configurations.
Performance measurements belong in Release once there is a workload to measure.

For this Clang/GCC setup, configure a separate build with AddressSanitizer and
UndefinedBehaviorSanitizer:

```sh
cmake -S . -B build/sanitize -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/sanitize
ctest --test-dir build/sanitize --output-on-failure
```

Sanitizers instrument the program to detect memory errors and undefined behavior
in executed code. Keep this build separate from performance measurements.

Generated files stay under `build/`, which Git ignores. Keep source files outside
that directory.

## Current verification

On 2026-10-03, Debug and Release builds succeeded without compiler warnings and
each passed the one registered smoke test. The Debug example printed `hello ECS`.
The separate AddressSanitizer/UndefinedBehaviorSanitizer build also passed that
test with no sanitizer diagnostics. Those checks verified only the initial build
setup.

On 2026-10-04, the reviewed Day 1 implementation passed 2/2 CTest tests in Debug,
Release, and the separate AddressSanitizer/UndefinedBehaviorSanitizer build,
without compiler warnings or sanitizer diagnostics. `entity_lifecycle` covers
distinct creation IDs, liveness, unknown IDs, destruction, repeated/invalid
destruction, unaffected entities, and creation afterward without ID reuse.
The ID exhaustion guard was reviewed but not exercised at runtime.
