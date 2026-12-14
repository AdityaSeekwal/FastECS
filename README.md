# FastECS

FastECS is a C++20 project for exploring Entity Component System design and
performance-oriented programming. Its current implementation provides a
single-threaded entity manager with generational handles, slot recycling,
generic sparse-set component storage, an entity registry with component queries,
a retained map-backed storage baseline, movement/gravity/boundary/lifetime
systems, and automated tests.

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
follows component count. Removal uses swap-and-pop: move the last component and
its full handle into the hole, repair that handle's sparse mapping, pop both
dense tails, and mark the removed sparse entry absent. Last/only removal skips
the move. Dense order is unspecified. Missing and stale handles are no-ops, and
components can be re-added after removal.

Removal uses O(1) container operations; the component's own move-assignment and
resource-destruction costs still depend on its type. Vector growth can invalidate
all component references, while removal invalidates references to removed and
relocated components. Reacquire references after structural changes.

## Registry

Registry privately owns an EntityManager and a map from std::type_index to
std::unique_ptr<IStorage>. Its public operations are create, destroy, and typed
add/get/has/remove/each. Creation delegates to the manager. Destruction validates the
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

## Component Queries

`registry.each<First, Rest...>(callback)` invokes the callback once for every
entity holding all requested component types. It passes stored component
references in template-argument order; entity visitation order is unspecified.
One, two, three, or more component types use the same implementation. The first
type's storage supplies candidate handles, and membership checks for the other
types filter that list. Missing, empty, or disjoint storage produces no matches;
querying never registers missing storage.

```cpp
registry.each<ecs::Position>([](ecs::Position& position) {
    position.x += 1.0f;
});

registry.each<ecs::Position, ecs::Velocity>(
    [](ecs::Position& position, ecs::Velocity& velocity) {
        position.x += velocity.x;
        position.y += velocity.y;
    }
);
```

`registry.each_entity<First, Rest...>(callback)` selects the same matches, but
passes the full entity handle before the component references:

```cpp
std::vector<ecs::Entity> pending;
registry.each_entity<ecs::Position>(
    [&pending](ecs::Entity entity, const ecs::Position& position) {
        if (position.y < 0.0f) {
            pending.push_back(entity);
        }
    }
);
for (const auto entity : pending) {
    registry.destroy(entity);
}
```

The handle includes both index and generation. A callback that accepts it by
value receives a copy it can save for later operations.

The callback can modify component fields. It must not create/destroy entities
or add/remove components during iteration, because structural changes can
invalidate the traversal and component references. Collect handles or commands
in an external container and apply them after `each()` or `each_entity()` returns. Callbacks are invoked
without requiring copies and can be named or inline lambdas, function pointers,
or move-only function objects. Exceptions from a callback propagate to its caller.

## Systems

`MovementSystem::update(Registry&, float dt)` queries Position + Velocity and
applies `position += velocity * dt` on both axes. The timestep is in seconds;
Velocity is read through a const reference and remains unchanged. Entities
missing either component are skipped, and a zero timestep leaves positions
unchanged for finite inputs.

```cpp
#include <ecs/systems.hpp>

ecs::MovementSystem movement;
ecs::GravitySystem gravity{-9.81f};
ecs::BoundarySystem boundary{-100.0f, 100.0f, -100.0f, 100.0f};
ecs::LifetimeSystem lifetime;
const float dt = 1.0f / 60.0f;
movement.update(registry, dt);
gravity.update(registry, dt);
boundary.update(registry);
lifetime.update(registry, dt);
```

`GravitySystem` stores a caller-supplied vertical acceleration in units per
second squared. Its update queries Velocity only and applies
`velocity.y += acceleration_y * dt`, leaving horizontal velocity and Position
unchanged. The constructor is explicit, so a number is not implicitly converted
into a gravity system. The acceleration sign determines its coordinate direction.

`BoundarySystem(min_x, max_x, min_y, max_y)` requires finite bounds and positive
extents, throwing `std::invalid_argument` for invalid configuration. Its
`update(Registry&)` queries Position + Velocity, clamps an outside coordinate
to the crossed edge, and sets that velocity component's sign to point inward
while preserving its magnitude. Each axis is processed independently, including
at corners. Interior and exact-edge values stay unchanged; repeated correction
does not flip the velocity again. Overshoot is clamped to the edge, and the next
movement update uses the corrected velocity. No timestep is needed for correction.

`Lifetime` stores remaining time in seconds in a single float, defaulting to zero.
`LifetimeSystem::update(Registry&, float dt)` subtracts the timestep from each
Lifetime and collects full handles whose remaining time is nonpositive. It
destroys those entities after the query finishes, removing all their components
before recycling their slots. Entities without Lifetime are unaffected. A zero
timestep preserves positive lifetimes but still expires already nonpositive
ones. The temporary deletion vector belongs to one update; it is not retained
across calls or registries. It may allocate when expirations are collected.

The caller owns and invokes system objects and chooses their execution order.
The registry owns entities and components. Using a fixed timestep makes the
sequence of updates reproducible. System implementations are compiled into the
core `ecs` library and require no graphics dependencies.
Order affects discrete-step results: movement before gravity uses the old
velocity, while gravity before movement uses the updated velocity.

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
The core, tests, benchmarks, and headless simulation have no third-party
dependencies. The optional demo downloads and builds SDL3 separately.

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
component storage, sparse-set lookup, registry lifecycle, component queries, system updates,
and allocation rollback tests.

The `particles` executable creates 10,000 entities with Position, Velocity,
Color, and Lifetime. Even-index particles live for two seconds; odd-index ones
live for one second. It runs four fixed 0.25-second updates in movement, gravity,
lifetime order, printing the remaining Lifetime count after each step:
`10000`, `10000`, `10000`, `5000`. The last update expires the one-second group.
It then prints `Survivors: 5000` and `Position checksum: 25630000`. The checksum
is the sum of surviving x and y coordinates accumulated in a double. Each
survivor must also have y=27, velocity=(100, 2), and one second remaining.
Counts, checksum, and those values are checked against independent expectations;
a mismatch prints an error and exits with a nonzero status, including in Release.
The executable is registered with CTest as `particle_simulation`.

For this fixture, surviving initial indices are 0, 2, ..., 9998. Each final
position is (i+100, 27), so the expected checksum is
`24995000 + 5000 * (100 + 27) = 25630000`. The quarter-second steps and chosen
values are exactly representable here; other timesteps may require float
tolerances. The checksum is a regression signal, not a unique encoding of every
particle's state.

Build and run it with:

```sh
cmake --build build/debug --target particles
./build/debug/particles
```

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

## Optional SDL Demo

Enable the separate demo build with:

```sh
cmake -S . -B build/demo -G Ninja -DCMAKE_BUILD_TYPE=Debug -DFASTECS_BUILD_DEMO=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/demo --target particles_demo -j 4
./build/demo/particles_demo
```

`FASTECS_BUILD_DEMO` defaults to OFF. Enabling it downloads SDL 3.4.18 from its
[official release](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.18)
using CMake FetchContent, verifies the archive's SHA-256 hash, and builds a static
SDL library. Only `particles_demo` links to SDL; the `ecs` library remains
independent. The initial download requires network access. Downloaded sources
and compiled dependencies stay inside the chosen build directory.

The `particles_demo` target exists only when the option is ON. Use `build/demo`
for this executable; the default `build/debug` configuration builds the headless
programs and tests. The demo target links both `ecs` and `SDL3::SDL3`, which
provides SDL's include directories as well as its library.

Currently `particles_demo` opens a 1000x700 window titled FastECS and draws a
cloud of 10,000 colorful points on a black background. Initial positions are
randomly sampled inside x=20..979 and y=20..679, with a fresh seed on each launch
and scene reset. The demo-local initialization helper also accepts an explicit
seed for reproducible checks. Initial velocity is (60,30) window units per second. Each frame
processes events, advances movement and boundary correction in fixed 1/60-second
steps with optional gravity and lifetime expiry, clears the background, queries ECS Position + Color to draw matching
entities, and presents the completed image once after the query. Each entity
supplies its own Position and Color. The base particles use a position-based RGB
gradient, from blue at the top-left toward yellow at the bottom-right; bursts
use an eight-color palette.

Elapsed time comes from SDL_GetTicksNS and accumulates in seconds. A rendered
frame can contain zero, one, or several simulation steps; fractional time carries
over to the next frame. Elapsed time is capped at 0.25 seconds per rendered frame
to limit catch-up work after a pause; time beyond that cap is deliberately
skipped. Boundary correction keeps coordinates inside x=0..999 and y=0..699 and
points velocity inward at an exceeded edge. Gravity starts enabled with downward
acceleration 40 units per second squared. The cloud moves and bounces.

| Control | Behavior |
|---|---|
| Left click | Emit a 24-particle burst with eight colors, radial velocities, upward bias, and 4–5-second simulated lifetimes |
| Right click | Remove all particles within 20 units of the pointer, including the radius |
| Up Arrow | Add 24 particles at the last mouse position, or the center before pointer movement; hold to repeat |
| Down Arrow | Remove up to 100 particles from anywhere, including base particles; hold to repeat |
| Left Arrow | Clear every particle, including the initial cloud |
| Right Arrow | Generate a fresh random scene with 10,000 colorful particles |
| P | Pause/resume movement, gravity, and lifetime countdowns; input and drawing remain active |
| G | Toggle gravity |
| Space | Same scene reset as Right Arrow, keeping pause/gravity settings |
| Escape / close button | Exit |

Input changes happen before simulation/render queries. Deletion and reset collect
full entity handles during traversal and destroy them afterward, preserving
generational identity. Reset and pause/resume discard accumulated time so paused
time is not replayed on resumption. Held-key repeat events repeat Up/Down batch
actions, while toggles, clear, and reset act once per press. Mouse position is
tracked from motion/click events and clamped to the window bounds for spawning.

Look at the top of the FastECS window to check FPS. After the initial
"FPS: warming up" title, it updates twice per second with FPS first, followed by
the current drawable-particle count, average ECS milliseconds per rendered frame,
and pause/gravity state. FPS is completed frames divided by measured elapsed
seconds and includes update, drawing, and the 16 ms idle pause. It is separate
from the simulation's fixed 60-steps-per-second timestep.
ECS/frame includes the fixed-step update loop (possibly zero or several ticks)
and excludes input processing, rendering, and the 16 ms idle pause. Paused frames
contribute zero ECS time. These live values describe the demo workload; the
separate benchmarks provide controlled comparisons.

Window and renderer ownership uses unique_ptr with SDL deleters; scope exit
destroys renderer, then window, and finally shuts down SDL. Errors report a
message and return a nonzero status, including failures during spawning or reset.
The loop's 16 ms pause is separate from the fixed simulation timestep.

For VS Code's C/C++ extension, set `compileCommands` in
`.vscode/c_cpp_properties.json` to an array containing
`${workspaceFolder}/build/demo/compile_commands.json`. This shares CMake's
per-file compiler options and SDL include paths with IntelliSense. If stale
header errors remain, run `Developer: Reload Window` from the Command Palette.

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
- Bounded removal move counts at 1, 4, and 128 components: one component move
  assignment for non-last removal, none for last/only removal, no self-moves,
  and successful subsequent removal of the relocated entity.
- Component queries: missing/empty storage without registration,
  exact-once visitation, stored-reference identity, persisted updates, removals
  and recycled generations, move-only values/callbacks, function pointers,
  generic lambdas, exception propagation, and destruction deferred until after
  iteration.
- Two- and three-type membership intersections, disjoint and partial matches,
  reversed callback argument order, updates to every referenced component,
  missing additional storage, removed/recycled handles, and move-only components
  passed as additional query arguments.
- Entity-aware queries: full-handle association, component argument order and
  reference identity, handle-copy independence, current generations after reuse,
  missing storage without registration, and deferred destruction using collected
  handles.
- Movement updates scaled by elapsed time on both axes, unchanged velocities,
  positive/negative motion, missing-component and empty cases, zero timestep,
  split constant-velocity updates, and sixty fixed steps with float tolerance.
- Configurable positive/negative/zero gravity, zero timestep, Velocity-only
  membership, unchanged positions and horizontal velocity, fixed-step gravity,
  explicit construction, and different movement/gravity execution orders.
- Boundary configuration accepts finite positive-area rectangles and rejects
  reversed, zero-sized, infinite, or NaN bounds.
- Boundary correction at all edges/corners, inward/outward/zero velocities,
  interior/exact-edge positions, large overshoot, repeated updates, missing
  components, and continued movement using the corrected velocity.
- Lifetime countdowns, simultaneous exact/overshot expirations, cleanup of all
  attached components, Lifetime-only entities, unaffected nonmatches, zero-time
  behavior, repeated updates, generational slot reuse, and system reuse across
  registries.

Storage-count checks use a private test helper, keeping diagnostic access out of
the public registry API.
Sparse-storage tests use private test access to check both mapping directions
and equal dense-vector lengths after successful and failed insertions.

Generation boundary tests use the actual 32-bit maximum. Index boundary tests
use a private test helper to lower the limit without allocating billions of slots.
Allocation failure injection is isolated in its own test executable.

All nine CTest checks have passed in Debug, Release, and the sanitizer build,
with no compiler warnings or sanitizer diagnostics in the verified runs.

## Repository Layout

```text
include/ecs/     Public entity, manager, component, hash, storage, and registry headers
src/            Core library implementation
examples/       Entity lifecycle and particle setup executables
benchmarks/     AoS/SoA movement experiment and timing summaries
tests/          Smoke, lifecycle, component, query, system, and allocation-failure tests
CMakeLists.txt  Library, executable, and CTest target definitions
```
