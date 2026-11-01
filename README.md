# FastECS

FastECS is a C++20 project for exploring Entity Component System design and
performance-oriented programming. Its current implementation provides a
single-threaded entity manager with generational handles, slot recycling,
generic sparse-set component storage, an entity registry, a retained map-backed
storage baseline, and automated tests.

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

## Map-backed Component Storage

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

## Sparse Component Storage

`SparseSet<T>` provides `add`, `emplace`, `has`, mutable `get`, and `remove` using packed
entity/component vectors and a sparse vector mapping entity indices to dense
positions. Membership compares the full stored handle, including its generation.
`emplace` constructs from forwarded arguments and returns the stored value by
reference; `add` delegates to that insertion path with its moved input value.
Sparse storage implements `IStorage`, supporting virtual removal and destruction
through an owning base pointer.
Occupied-index emplacement rejects before construction and leaves forwarded
arguments unconsumed, although argument expressions are evaluated before the call.
One component can occupy each entity index; adding another component at that
index throws `std::logic_error`, even if its generation differs. The registry
uses sparse storage; `ComponentStorage<T>` remains the map-backed comparison
baseline with its own tests.

Components must have nothrow move construction and move assignment, enforced
with compile-time checks. Insertion grows sparse storage with absent sentinels,
appends the handle and constructs the component, then stores their sparse mapping. If
component allocation or construction fails, the handle append is undone and the exception is
propagated. An allocation failure leaves the new component absent and supports
retry; expanded sparse storage may remain as empty slots. Occupied-index
rejection preserves the component already stored.

Sparse memory usage follows the highest inserted index, while dense storage
follows component count. Removal preserves dense order by erasing both dense
entries, marking the removed sparse entry absent, and repairing the mappings for
shifted elements. It costs O(n); missing and stale handles are no-ops. Components
can be re-added to the same handle or a replacement generation after removal.
Vector growth and removal can invalidate component references; reacquire them
after structural changes.

## Registry

Registry privately owns an EntityManager and a map from std::type_index to
std::unique_ptr<IStorage>. Its public operations are create, destroy, and typed
add/get/has/remove. Creation delegates to the manager. Destruction validates the
full handle, removes its components from every registered storage, then recycles
or retires the entity through the manager.
Destroying an invalid handle is a harmless no-op.

add<T> supports user-defined value component types and registers an empty
SparseSet<T> on the first valid add for that type. Later entities reuse the same
storage. Component types must be unqualified, non-reference types with nothrow
move construction and move assignment. The type key always identifies the
matching concrete SparseSet<T>.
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
non-null pointer to the matching SparseSet<T>; typed lookup borrows that
object without transferring ownership. Empty registered storages are retained.
Component additions and removals can invalidate references returned by get;
reacquire references after structural changes, including entity destruction.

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

The example demonstrates component removal, entity destruction, index reuse,
and protection against stale handles. CTest runs the smoke, entity lifecycle,
component storage, sparse-set lookup, registry lifecycle, and allocation rollback tests.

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

## Layout Benchmark

The standalone `layout_benchmark` executable compares two vector layouts for
movement. AoS stores a Position, Velocity, and Color together in each record;
SoA stores each component type in a separate vector. Both apply
`position += velocity * dt` to x and y; colors remain unchanged.

```sh
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --target layout_benchmark
./build/release/layout_benchmark
```

Each input size uses ten samples and alternates which layout is timed first.
Every sample starts with freshly initialized matching data and one warm-up pass
per layout. The timed batch performs 100 million object updates: 100,000 passes
for 1K records, 10,000 for 10K, and 1,000 for 100K. Allocation, initialization,
warm-up, destruction, validation, checksums, statistics, and printing are outside
the timed regions. The code uses `std::chrono::steady_clock`, compares every
resulting position, prints checksums, and reports minimum, median, and maximum
batch times. Sorting for summaries preserves the original sample order.

Example measurements from November 1, 2026, on an Apple M2 with 8 CPU cores and
8 GB RAM, macOS 27.2 (26B123), Apple Clang 21.0.0 (clang-2100.3.34.2), ARM64,
C++20, Release `-O3 -DNDEBUG`, without sanitizers or third-party benchmark
dependencies:

| Records | Layout | Minimum (ms) | Median (ms) | Maximum (ms) |
| ---: | --- | ---: | ---: | ---: |
| 1,000 | AoS | 49.724 | 50.268 | 77.706 |
| 1,000 | SoA | 11.315 | 11.610 | 12.601 |
| 10,000 | AoS | 66.845 | 67.076 | 67.449 |
| 10,000 | SoA | 21.110 | 21.169 | 21.351 |
| 100,000 | AoS | 67.167 | 67.294 | 67.848 |
| 100,000 | SoA | 20.930 | 21.107 | 21.535 |

SoA had lower median batch times for this movement workload in this run.
Separate arrays keep unused colors outside the component ranges visited by
movement. These timings alone do not identify how much cache behavior,
vectorization, or other compiler optimizations contributed to the difference.
AoS and SoA both store 32 bytes of component values per object on this build;
movement uses only the 16 bytes of Position and Velocity. The useful layout
depends on which fields an operation accesses. Minimum and maximum describe the
observed sample range, rather than a confidence interval.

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
- Map and sparse storage removal through IStorage references and owning base pointers, including
  exactly-once resource cleanup when the concrete storage is destroyed.
- Generic registry custom types, lazy registration, storage reuse, missing storage
  versus missing components, move-only ownership, and cleanup across registered types.
- Allocation failures during first registration/add, followed by successful retry.
- Registry lifecycle/error checks with the sparse backend, plus successive
  injected allocation failures through type registration and sparse insertion.
- Empty sparse-set membership and missing get throwing `std::out_of_range`,
  including maximum-index queries and unchanged absence after failed lookup.
- Sparse insertion, sentinel holes, lower-index insertion, repeated growth,
  mutable references, duplicate and generation-conflict rejection, non-default
  values, move-only ownership, and exactly-once resource cleanup.
- Injected sparse/dense allocation failures, mapping and dense-length invariants,
  preservation of existing components, retry, and failed maximum-index growth
  intercepted before allocating large memory.
- Sparse emplacement with field arguments or no arguments, returned-reference
  identity, lvalue/rvalue forwarding, unconsumed duplicate inputs, constructor
  failure with retry, and move-only resource ownership.
- Sparse removal of first, middle, last, and only entries; missing/stale/repeated
  removal; re-addition and generation reuse; repaired mappings and surviving
  values; exactly-once resource release; and allocation-free removal of Position.

Storage-count checks use a private test helper, keeping diagnostic access out of
the public registry API.
Sparse-storage tests use private test access to check both mapping directions
and equal dense-vector lengths after successful and failed insertions.

Generation boundary tests use the actual 32-bit maximum. Index boundary tests
use a private test helper to lower the limit without allocating billions of slots.
Allocation failure injection is isolated in its own test executable.

All six CTest suites have passed in Debug, Release, and the sanitizer build,
with no compiler warnings or sanitizer diagnostics in the verified runs.

## Repository Layout

```text
include/ecs/     Public entity, manager, component, hash, storage, and registry headers
src/            Core library implementation
examples/       Small client executable
benchmarks/     AoS/SoA movement experiment and timing summaries
tests/          Smoke, entity/registry lifecycle, component, and allocation-failure tests
CMakeLists.txt  Library, executable, and CTest target definitions
```
