# FastECS

FastECS is a C++20 project for exploring Entity Component System design and
performance-oriented programming. Its current implementation provides a
single-threaded entity manager with generational handles, slot recycling,
generic map-backed component storage, an entity registry, and automated tests.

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

ComponentStorage<T> implements IStorage's virtual remove operation. Different
typed storages can be accessed through this common interface for removal.
Its virtual destructor supports owning a concrete storage through
std::unique_ptr<IStorage>, including destruction of its stored components.

## Registry

Registry privately owns an EntityManager and a map from std::type_index to
std::unique_ptr<IStorage>. Its public operations are create, destroy, and typed
add/get/has/remove. Creation delegates to the manager. Destruction validates the
full handle, removes its components from every registered storage, then recycles
or retires the entity through the manager.
Destroying an invalid handle is a harmless no-op.

add<T> supports user-defined value component types and registers an empty
ComponentStorage<T> on the first valid add for that type. Later entities reuse
the same storage. Component types must be unqualified and non-reference types;
this keeps the type key and concrete storage specialization consistent.
add checks the entity's current liveness before registration or insertion.
Dead, stale, or unknown handles throw std::invalid_argument; duplicate components
throw std::logic_error.
has<T> is a const membership check returning false for invalid handles or absent
components. get<T> returns a reference to the stored component and throws
std::out_of_range for invalid handles, unregistered storage, or absent components.
remove<T> removes only the selected component and keeps the entity alive.
Invalid handles, missing components, and repeated removal are harmless no-ops.
The component can be added again to the same live entity.
has/get/remove never register missing storage. Each stored type key owns a
non-null pointer to the matching ComponentStorage<T>; typed lookup borrows that
object without transferring ownership. Empty registered storages are retained.

If an allocation fails during registration or insertion, no component is added;
retry is supported. A failed insertion may leave an empty, valid storage registered.

If manager destruction fails while recording a free index, it restores entity
liveness but the registry's component cleanup remains completed. Registry
destruction does not roll back removed components.

## Example

```cpp
#include <ecs/registry.hpp>
#include <ecs/components.hpp>
#include <cassert>

struct Health { int value; };

int main() {
    ecs::Registry registry;

    const auto original = registry.create();
    registry.add<ecs::Position>(original, {10.0f, 20.0f});
    registry.add<ecs::Velocity>(original, {2.0f, 3.0f});
    registry.add<Health>(original, {100});
    assert(registry.get<Health>(original).value == 100);
    registry.get<ecs::Position>(original).x += registry.get<ecs::Velocity>(original).x;
    assert(registry.get<ecs::Position>(original).x == 12.0f);

    registry.remove<ecs::Velocity>(original);
    assert(!registry.has<ecs::Velocity>(original));
    assert(registry.has<ecs::Position>(original));

    registry.destroy(original);
    assert(!registry.has<ecs::Position>(original));
    assert(!registry.has<Health>(original));

    const auto replacement = registry.create();
    assert(replacement.index == original.index);
    assert(replacement != original);
    registry.add<ecs::Position>(replacement, {30.0f, 40.0f});

    // A stale handle cannot remove the replacement's component.
    registry.remove<ecs::Position>(original);
    assert(registry.get<ecs::Position>(replacement).x == 30.0f);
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
storage, registry lifecycle, and allocation rollback tests.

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
- Registry create/destroy, slot reuse, and harmless destruction of unknown,
  fabricated-generation, repeated, and stale handles.
- Registry insertion of Position and Velocity, duplicate rejection, invalid
  handle rejection, and preservation of replacement components after stale destroy.
- Registry lookup through const membership checks, get reference updates, missing
  component errors, and duplicate value preservation. Forced destruction failure
  verifies that components are erased while entity liveness is restored, followed
  by a successful retry and reuse.
- Registry removal, repeated removal, missing/invalid-handle no-ops, re-addition
  to the same live entity, and preservation of other component types and entities.
- Storage removal through IStorage references and owning base pointers, including
  exactly-once resource cleanup when the concrete storage is destroyed.
- Generic registry custom types, lazy registration, storage reuse, missing storage
  versus missing components, move-only ownership, and cleanup across registered types.
- Allocation failures during first registration/add, followed by successful retry.

Storage-count checks use a private test helper, keeping diagnostic access out of
the public registry API.

Generation boundary tests use the actual 32-bit maximum. Index boundary tests
use a private test helper to lower the limit without allocating billions of slots.
Allocation failure injection is isolated in its own test executable.

All five CTest suites have passed in Debug, Release, and the sanitizer build,
with no compiler warnings or sanitizer diagnostics in the verified runs.

## Repository Layout

```text
include/ecs/     Public entity, manager, component, hash, storage, and registry headers
src/            Core library implementation
examples/       Small client executable
tests/          Smoke, entity/registry lifecycle, component, and allocation-failure tests
CMakeLists.txt  Library, executable, and CTest target definitions
```
