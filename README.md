# FastECS

FastECS is a C++20 project for exploring Entity Component System design and
performance-oriented programming. Its current implementation provides a
single-threaded entity manager with generational handles, slot recycling,
map-backed Position storage, and automated tests.

## Entity Handles

An entity identifies a slot through two 32-bit values:

```cpp
struct Entity {
    std::uint32_t index;
    std::uint32_t generation;
    bool operator==(const Entity&) const = default;
};
```

The index locates the slot. The generation identifies its current lifetime.
Equality compares both fields, so `{0, 1}` and `{0, 2}` are different entities
even though they use the same slot.

## How It Works

The manager owns a vector of slot records and a free list of reusable indices.
Each slot records its current generation and whether it is alive.

- **Creation:** Reuses an index from the free list when available. Otherwise,
  appends a new slot with generation 1. The returned handle contains the slot's
  index and current generation.
- **Validation:** A handle is alive only if its index is in bounds, its slot is
  alive, and its generation matches the slot's generation.
- **Destruction:** Validates the handle, marks the slot dead, advances its
  generation, and records the index for reuse. Unknown, dead, or stale handles
  are harmless no-ops.
- **Exhaustion:** A slot at maximum generation is permanently retired rather
  than allowing its generation to wrap. Fresh creation beyond the 32-bit index
  limit throws `std::overflow_error`; available slots can still be recycled.

If recording a free index fails during destruction, the manager restores the
slot's original generation and alive state, then propagates the exception.
The original handle remains valid so the caller can retry destruction.

| API | Result |
| --- | --- |
| `Entity create()` | Returns a handle to a live entity. |
| `bool is_alive(Entity) const` | Returns false for unknown, dead, or stale handles. |
| `void destroy(Entity)` | Invalidates a live handle and makes its slot reusable, or retires it at generation exhaustion. |

## Component Storage

Position and Velocity are data structs containing float x and y fields, both
initialized to zero by default. `ComponentStorage<T>` stores values of the
chosen component type in a `std::unordered_map<Entity, T, EntityHash>`.

Each storage owns its component values and identifies them by the full entity handle.
EntityHash combines the generation and index into a 64-bit integer before
hashing it; key equality checks both fields even when hashes collide.

| API | Result |
| --- | --- |
| `void add(Entity, T)` | Stores a value; duplicates throw `std::logic_error` without replacing it. |
| `T& emplace(Entity, Args&&...)` | Constructs a component from forwarded arguments and returns a reference; duplicates throw `std::logic_error`. |
| `T& get(Entity)` | Returns a reference to the stored value; missing components throw `std::out_of_range`. |
| `bool has(Entity) const` | Reports whether the exact handle has a component. |
| `void remove(Entity)` | Erases the matching component; absence is a no-op. |

This storage checks membership independently of entity liveness. Destroying
an entity in EntityManager does not automatically remove its stored
components; callers currently coordinate these operations. A reference returned
by get must not be used after its component is removed or the storage is destroyed.

For example, these are independent storages:

```cpp
ecs::ComponentStorage<ecs::Position> positions;
ecs::ComponentStorage<ecs::Velocity> velocities;
```

The template definitions live in the header so callers can instantiate storage
for their chosen component type. add takes its component by value and moves that
local parameter into the map. Move-only components can be passed as rvalues.
A rejected duplicate add may consume an incoming rvalue; it preserves the
component already stored rather than restoring the caller's argument.

emplace uses try_emplace to construct the component directly in the map. On a
duplicate, it does not construct a new component or move from forwarded
arguments. Argument expressions are still evaluated before the function call.
If component construction throws, the new key remains absent.

## Example

```cpp
#include <ecs/entity_manager.hpp>
#include <cassert>

int main() {
    ecs::EntityManager manager;

    const auto original = manager.create();
    assert(manager.is_alive(original));

    manager.destroy(original);
    assert(!manager.is_alive(original));

    const auto replacement = manager.create();
    assert(replacement.index == original.index);
    assert(replacement != original);
    assert(manager.is_alive(replacement));

    // The stale handle cannot destroy the replacement entity.
    manager.destroy(original);
    assert(manager.is_alive(replacement));
}
```

## Build and Test

Requires a C++20 compiler and CMake 3.20 or newer. These commands use Ninja.
There are no third-party C++ dependencies.

Verified toolchain: Apple Clang 21.0.0, CMake 4.3.2, Ninja 1.13.2, and Git 2.54.0
on ARM64 macOS.

From the repository root:

```sh
cmake -S . -B build/debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug
./build/debug/hello_ecs
ctest --test-dir build/debug --output-on-failure
```

The example prints `hello ECS`. CTest runs the smoke, entity lifecycle, component
storage, and allocation rollback tests.

For an optimized build:

```sh
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release
ctest --test-dir build/release --output-on-failure
```

For AddressSanitizer and UndefinedBehaviorSanitizer with Clang or GCC:

```sh
cmake -S . -B build/sanitize -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/sanitize
ctest --test-dir build/sanitize --output-on-failure
```

## Test Coverage

- Fresh entity creation and full-handle equality.
- Alive, dead, unknown, stale, and fabricated-generation handles.
- Slot reuse with an advanced generation.
- Repeated destruction without duplicate free-list entries.
- Generation exhaustion and permanent retirement.
- Index exhaustion, unchanged state after failure, and reuse at the limit.
- Forced allocation failure, rollback, and a successful destruction retry.
- Position insertion, owned copies, updates through references, duplicate
  rejection, missing lookup, removal, repeated removal, and reinsertion.
- Component keys with equal handles, different generations at one index, and
  maximum 32-bit index/generation fields.
- Independent Position and Velocity storage, reference updates, duplicate
  rejection, and removal without affecting the other component type.
- Move-only resource ownership, cleanup after duplicate rejection, and exactly
  one resource destruction on removal or storage destruction.
- Emplacement with zero or multiple constructor arguments, reference updates,
  preserved lvalue/rvalue categories, move-only arguments, duplicate insertion
  without consuming an argument, and retry after a constructor exception.

Generation boundary tests use the actual 32-bit maximum. Index boundary tests
use a private test helper to lower the limit without allocating billions of slots.
Allocation failure injection is isolated in its own test executable.

All four CTest suites have passed in Debug, Release, and the sanitizer build,
with no compiler warnings or sanitizer diagnostics in the verified runs.

## Repository Layout

```text
include/ecs/     Public entity, manager, component, hash, and storage headers
src/            Core library implementation
examples/       Small client executable
tests/          Smoke, lifecycle, component, and allocation-failure tests
CMakeLists.txt  Library, executable, and CTest target definitions
```
