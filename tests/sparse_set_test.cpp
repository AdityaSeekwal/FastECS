#include <ecs/components.hpp>
#include <ecs/sparse_set.hpp>

#include "sparse_set_test_access.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

void check(bool condition, const char* description) {
    if (!condition) {
        throw std::runtime_error(description);
    }
}

struct NonDefaultValue {
    int value;
    explicit NonDefaultValue(int initial_value) noexcept : value{initial_value} {}
};

struct TrackedResource {
    int value;
    int& destructions;

    TrackedResource(int initial_value, int& count) : value{initial_value}, destructions{count} {}
    ~TrackedResource() { ++destructions; }
};

struct ForwardingInput {
    bool consumed{false};
};

struct ForwardingProbe {
    bool received_rvalue;

    explicit ForwardingProbe(ForwardingInput&) : received_rvalue{false} {}
    explicit ForwardingProbe(ForwardingInput&& input) : received_rvalue{true} {
        input.consumed = true;
    }
};

struct CheckedValue {
    int value;

    CheckedValue(int initial_value, int& construction_count) : value{initial_value} {
        ++construction_count;
        if (initial_value < 0) {
            throw std::runtime_error("Negative test component value");
        }
    }
};

struct MoveCounts {
    std::size_t constructions{};
    std::size_t assignments{};
    std::size_t self_assignments{};
};

struct MoveCountedValue {
    int value;
    MoveCounts* counts;

    MoveCountedValue(int initial_value, MoveCounts& counter) noexcept
        : value{initial_value}, counts{&counter} {}

    MoveCountedValue(const MoveCountedValue&) = delete;
    MoveCountedValue& operator=(const MoveCountedValue&) = delete;

    MoveCountedValue(MoveCountedValue&& other) noexcept
        : value{other.value}, counts{other.counts} {
        ++counts->constructions;
        other.value = -1;
    }

    MoveCountedValue& operator=(MoveCountedValue&& other) noexcept {
        ++counts->assignments;
        if (this == &other) {
            ++counts->self_assignments;
            value = -1;
            return *this;
        }
        value = other.value;
        counts = other.counts;
        other.value = -1;
        return *this;
    }
};

} // namespace

int main() {
    try {
        ecs::SparseSet<ecs::Position> storage;
        const auto& read_only = storage;
        const ecs::Entity missing_entities[] = {
            {0, 1},
            {7, 3},
            {std::numeric_limits<std::uint32_t>::max(), 1},
        };

        for (const auto entity : missing_entities) {
            if (read_only.has(entity)) {
                std::cerr << "Empty sparse storage must report missing components\n";
                return 1;
            }

            try {
                storage.get(entity);
                std::cerr << "Missing sparse component lookup must throw out_of_range\n";
                return 1;
            } catch (const std::out_of_range&) {
                // Absence is reported without creating a component.
            }

            if (read_only.has(entity)) {
                std::cerr << "Failed lookup must leave the component absent\n";
                return 1;
            }
        }

        const ecs::Entity first{7, 3};
        const ecs::Entity lower_index{0, 1};
        const ecs::Entity later{64, 2};
        storage.add(first, {10.0f, 20.0f});
        check(ecs::SparseSetTestAccess::invariants_hold(storage), "First insertion must preserve mappings");
        check(read_only.has(first) && storage.get(first).x == 10.0f && storage.get(first).y == 20.0f,
              "Insertion must expose the exact handle and its component");

        auto& position = storage.get(first);
        position.x = 15.0f;
        check(storage.get(first).x == 15.0f, "get must return the stored value by reference");

        storage.add(lower_index, {30.0f, 40.0f});
        check(ecs::SparseSetTestAccess::invariants_hold(storage), "Lower-index insertion must preserve mappings");
        check(read_only.has(first), "Lower-index insertion must not shrink sparse storage");
        storage.add(later, {50.0f, 60.0f});
        check(ecs::SparseSetTestAccess::invariants_hold(storage), "Sparse growth must preserve mappings");
        check(storage.get(first).x == 15.0f && storage.get(first).y == 20.0f &&
              storage.get(lower_index).x == 30.0f && storage.get(lower_index).y == 40.0f &&
              storage.get(later).x == 50.0f && storage.get(later).y == 60.0f,
              "Growth must preserve every existing component");

        for (const auto missing : {ecs::Entity{1, 1}, ecs::Entity{7, 2}, ecs::Entity{65, 1},
                                   ecs::Entity{std::numeric_limits<std::uint32_t>::max(), 1}}) {
            check(!read_only.has(missing), "Holes, wrong generations, and unknown indices must be absent");
            bool missing_error = false;
            try {
                storage.get(missing);
            } catch (const std::out_of_range&) {
                missing_error = true;
            }
            check(missing_error, "Missing lookup in populated storage must throw out_of_range");
        }

        for (const auto occupied : {first, ecs::Entity{7, 4}}) {
            bool conflict_error = false;
            try {
                storage.add(occupied, {99.0f, 100.0f});
            } catch (const std::logic_error&) {
                conflict_error = true;
            }
            check(conflict_error, "An occupied index must reject both duplicate and different-generation adds");
            check(ecs::SparseSetTestAccess::invariants_hold(storage), "Rejected add must preserve mappings");
            check(storage.get(first).x == 15.0f && storage.get(first).y == 20.0f,
                  "Rejected add must preserve the original component");
            check(!storage.has({7, 4}), "A rejected generation must remain absent");
        }

        ecs::SparseSet<ecs::Position> growing;
        for (std::uint32_t i = 0; i < 128; ++i) {
            const float value = static_cast<float>(i);
            growing.add({i * 3, 1}, {value, -value});
            check(ecs::SparseSetTestAccess::invariants_hold(growing), "Repeated insertion must preserve mappings");
        }
        for (std::uint32_t i = 0; i < 128; ++i) {
            const auto& value = growing.get({i * 3, 1});
            check(value.x == static_cast<float>(i) && value.y == -static_cast<float>(i),
                  "Vector growth must preserve inserted values");
        }

        ecs::SparseSet<NonDefaultValue> non_default;
        non_default.add({2, 1}, NonDefaultValue{42});
        check(non_default.get({2, 1}).value == 42, "Insertion must support non-default-constructible values");
        check(ecs::SparseSetTestAccess::invariants_hold(non_default), "Non-default values must preserve mappings");

        int destructions = 0;
        {
            ecs::SparseSet<std::unique_ptr<TrackedResource>> resources;
            auto input = std::make_unique<TrackedResource>(7, destructions);
            resources.add({5, 1}, std::move(input));
            resources.add({0, 1}, std::make_unique<TrackedResource>(8, destructions));
            check(!input && destructions == 0, "Insertion and growth must transfer resource ownership");
            check(resources.get({5, 1})->value == 7 && resources.get({0, 1})->value == 8,
                  "Move-only components must retain their resources");
            bool duplicate_error = false;
            try {
                resources.add({5, 1}, std::make_unique<TrackedResource>(9, destructions));
            } catch (const std::logic_error&) {
                duplicate_error = true;
            }
            check(duplicate_error && destructions == 1 && resources.get({5, 1})->value == 7,
                  "Duplicate add must release the incoming resource and preserve the stored resource");
            check(ecs::SparseSetTestAccess::invariants_hold(resources), "Move-only values must preserve mappings");
        }
        check(destructions == 3, "Storage destruction must release each owned resource exactly once");

        ecs::SparseSet<ecs::Position> emplaced_positions;
        auto& emplaced = emplaced_positions.emplace({5, 1}, 10.0f, 20.0f);
        check(&emplaced == &emplaced_positions.get({5, 1}) && emplaced.x == 10.0f && emplaced.y == 20.0f,
              "emplace must construct fields and return the actual stored component");
        emplaced.x = 30.0f;
        check(emplaced_positions.get({5, 1}).x == 30.0f, "The returned emplace reference must allow updates");
        const auto& zero = emplaced_positions.emplace({0, 1});
        check(zero.x == 0.0f && zero.y == 0.0f, "Zero-argument emplace must default-initialize the component");
        check(ecs::SparseSetTestAccess::invariants_hold(emplaced_positions), "Emplacement must preserve mappings");

        ecs::SparseSet<std::string> strings;
        check(strings.emplace({3, 1}, 4, 'x') == "xxxx", "emplace must forward multiple constructor arguments");
        check(strings.emplace({1, 1}).empty(), "emplace must support a zero-argument string constructor");
        check(strings.get({3, 1}) == "xxxx" && ecs::SparseSetTestAccess::invariants_hold(strings),
              "Emplacement growth must preserve existing nontrivial components");

        ecs::SparseSet<ForwardingProbe> forwarded;
        ForwardingInput lvalue;
        check(!forwarded.emplace({0, 1}, lvalue).received_rvalue && !lvalue.consumed,
              "emplace must preserve an lvalue argument");
        ForwardingInput rvalue;
        check(forwarded.emplace({3, 1}, std::move(rvalue)).received_rvalue && rvalue.consumed,
              "emplace must preserve an rvalue argument");
        for (const auto occupied : {ecs::Entity{3, 1}, ecs::Entity{3, 2}}) {
            ForwardingInput rejected;
            bool conflict_error = false;
            try {
                forwarded.emplace(occupied, std::move(rejected));
            } catch (const std::logic_error&) {
                conflict_error = true;
            }
            check(conflict_error && !rejected.consumed && forwarded.get({3, 1}).received_rvalue,
                  "Rejected emplacement must skip construction and preserve its forwarded input");
            check(ecs::SparseSetTestAccess::invariants_hold(forwarded), "Rejected emplacement must preserve mappings");
        }

        ecs::SparseSet<CheckedValue> checked;
        int construction_count = 0;
        checked.emplace({0, 1}, 5, construction_count);
        bool construction_error = false;
        try {
            checked.emplace({64, 1}, -1, construction_count);
        } catch (const std::runtime_error&) {
            construction_error = true;
        }
        check(construction_error && construction_count == 2 && !checked.has({64, 1}),
              "A throwing constructor must leave the new component absent");
        check(ecs::SparseSetTestAccess::invariants_hold(checked) && checked.get({0, 1}).value == 5,
              "A throwing constructor must roll back the handle and preserve existing components");
        checked.emplace({64, 1}, 12, construction_count);
        check(construction_count == 3 && checked.get({64, 1}).value == 12 &&
              ecs::SparseSetTestAccess::invariants_hold(checked),
              "Emplacement must succeed when retried after constructor failure");
        bool duplicate_constructor_skipped = false;
        try {
            checked.emplace({64, 1}, -1, construction_count);
        } catch (const std::logic_error&) {
            duplicate_constructor_skipped = true;
        }
        check(duplicate_constructor_skipped && construction_count == 3 && checked.get({64, 1}).value == 12,
              "Duplicate emplacement must reject before invoking the component constructor");

        int emplaced_destructions = 0;
        {
            ecs::SparseSet<std::unique_ptr<TrackedResource>> resources;
            auto input = std::make_unique<TrackedResource>(10, emplaced_destructions);
            resources.emplace({0, 1}, std::move(input));
            check(!input && resources.get({0, 1})->value == 10, "emplace must transfer move-only ownership");
            {
                auto rejected = std::make_unique<TrackedResource>(20, emplaced_destructions);
                bool duplicate_error = false;
                try {
                    resources.emplace({0, 1}, std::move(rejected));
                } catch (const std::logic_error&) {
                    duplicate_error = true;
                }
                check(duplicate_error && rejected && rejected->value == 20 && emplaced_destructions == 0,
                      "Duplicate emplace must leave the caller's move-only input owned by the caller");
            }
            check(emplaced_destructions == 1 && resources.get({0, 1})->value == 10 &&
                  ecs::SparseSetTestAccess::invariants_hold(resources),
                  "Rejected emplacement must preserve the existing resource");
        }
        check(emplaced_destructions == 2, "Emplaced resources must each be destroyed exactly once");

        const ecs::Entity removal_entities[] = {{7, 3}, {0, 1}, {20, 2}, {4, 1}};
        for (const std::size_t removed_position : {0U, 1U, 3U}) {
            ecs::SparseSet<ecs::Position> removable;
            for (std::size_t i = 0; i < 4; ++i) {
                const float value = static_cast<float>(i);
                removable.emplace(removal_entities[i], value, value + 0.5f);
            }

            for (const auto missing : {ecs::Entity{1, 1}, ecs::Entity{7, 2},
                                      ecs::Entity{std::numeric_limits<std::uint32_t>::max(), 1}}) {
                removable.remove(missing);
                check(ecs::SparseSetTestAccess::invariants_hold(removable), "Missing removal must preserve mappings");
                for (std::size_t i = 0; i < 4; ++i) {
                    check(removable.get(removal_entities[i]).x == static_cast<float>(i),
                          "Missing or stale removal must preserve every component");
                }
            }

            const auto removed = removal_entities[removed_position];
            removable.remove(removed);
            check(ecs::SparseSetTestAccess::invariants_hold(removable), "Removal must preserve both mapping directions");
            check(!removable.has(removed), "Removed component must become absent");
            bool removed_missing = false;
            try {
                removable.get(removed);
            } catch (const std::out_of_range&) {
                removed_missing = true;
            }
            check(removed_missing, "get must report absence after removal");
            removable.remove(removed);
            check(ecs::SparseSetTestAccess::invariants_hold(removable), "Repeated removal must be harmless");
            for (std::size_t i = 0; i < 4; ++i) {
                if (i != removed_position) {
                    const auto& value = removable.get(removal_entities[i]);
                    check(value.x == static_cast<float>(i) && value.y == static_cast<float>(i) + 0.5f,
                          "Removal must preserve every remaining handle and component value");
                }
            }

            removable.emplace(removed, 90.0f, 91.0f);
            check(ecs::SparseSetTestAccess::invariants_hold(removable) && removable.get(removed).x == 90.0f,
                  "A removed component can be re-added to the same handle");
            removable.remove(removed);
            const ecs::Entity replacement{removed.index, removed.generation + 1};
            removable.emplace(replacement, 100.0f, 101.0f);
            removable.remove(removed);
            check(ecs::SparseSetTestAccess::invariants_hold(removable) &&
                  !removable.has(removed) && removable.get(replacement).x == 100.0f,
                  "Stale removal must preserve a replacement generation at the same index");

            for (const auto entity : removal_entities) {
                removable.remove(entity);
                check(ecs::SparseSetTestAccess::invariants_hold(removable), "Successive removals must preserve mappings");
            }
            removable.remove(replacement);
            check(ecs::SparseSetTestAccess::invariants_hold(removable) && !removable.has(replacement),
                  "Removing the final component must leave a valid empty storage");
            removable.emplace({2, 1}, 12.0f, 13.0f);
            check(ecs::SparseSetTestAccess::invariants_hold(removable) && removable.get({2, 1}).y == 13.0f,
                  "Storage must remain usable after all components are removed");
        }

        ecs::SparseSet<ecs::Position> only;
        only.remove({7, 1});
        only.emplace({7, 1}, 1.0f, 2.0f);
        only.remove({7, 1});
        only.remove({7, 1});
        check(!only.has({7, 1}) && ecs::SparseSetTestAccess::invariants_hold(only),
              "Removing the only component and repeated empty removal must be safe");

        int removed_destructions = 0;
        {
            ecs::SparseSet<std::unique_ptr<TrackedResource>> resources;
            resources.emplace({7, 1}, std::make_unique<TrackedResource>(1, removed_destructions));
            resources.emplace({0, 1}, std::make_unique<TrackedResource>(2, removed_destructions));
            resources.emplace({20, 1}, std::make_unique<TrackedResource>(3, removed_destructions));
            resources.remove({0, 1});
            check(removed_destructions == 1 && resources.get({7, 1})->value == 1 &&
                  resources.get({20, 1})->value == 3 && ecs::SparseSetTestAccess::invariants_hold(resources),
                  "Middle removal must release one resource and preserve surviving ownership");
            resources.remove({0, 1});
            resources.remove({20, 2});
            check(removed_destructions == 1, "Missing and stale removal must not destroy another resource");
            resources.remove({7, 1});
            resources.remove({20, 1});
            check(removed_destructions == 3 && ecs::SparseSetTestAccess::invariants_hold(resources),
                  "Successive removals must release each resource exactly once");
            resources.emplace({20, 2}, std::make_unique<TrackedResource>(4, removed_destructions));
            resources.remove({20, 1});
            check(removed_destructions == 3 && resources.get({20, 2})->value == 4,
                  "Stale removal must preserve replacement resource ownership");
        }
        check(removed_destructions == 4, "Storage destruction must release the surviving resource exactly once");

        int base_destructions = 0;
        {
            auto concrete = std::make_unique<ecs::SparseSet<std::unique_ptr<TrackedResource>>>();
            auto* borrowed = concrete.get();
            concrete->emplace({7, 1}, std::make_unique<TrackedResource>(1, base_destructions));
            concrete->emplace({0, 1}, std::make_unique<TrackedResource>(2, base_destructions));

            std::unique_ptr<ecs::IStorage> erased = std::move(concrete);
            erased->remove({7, 1});
            check(base_destructions == 1 && !borrowed->has({7, 1}) &&
                  borrowed->get({0, 1})->value == 2 &&
                  ecs::SparseSetTestAccess::invariants_hold(*borrowed),
                  "Removal through IStorage must dispatch to sparse removal and repair mappings");
            erased->remove({7, 1});
            check(base_destructions == 1, "Repeated base-interface removal must be harmless");
        }
        check(base_destructions == 2,
              "Destruction through IStorage ownership must destroy the sparse set and surviving resource");

        const auto entity_at = [](std::size_t i) {
            return ecs::Entity{static_cast<std::uint32_t>(i * 3 + 7),
                               static_cast<std::uint32_t>(i % 5 + 1)};
        };
        for (const std::size_t count : {1U, 4U, 128U}) {
            const std::size_t positions[] = {0, count / 2, count - 1};
            for (const auto removed_position : positions) {
                MoveCounts moves;
                ecs::SparseSet<MoveCountedValue> bounded;
                for (std::size_t i = 0; i < count; ++i) {
                    bounded.emplace(entity_at(i), static_cast<int>(i), moves);
                }

                // Exclude all moves made while growing the input vectors.
                moves = {};
                bounded.remove(entity_at(removed_position));
                const std::size_t expected_assignments = removed_position == count - 1 ? 0 : 1;
                check(moves.assignments == expected_assignments && moves.constructions == 0 &&
                      moves.self_assignments == 0,
                      "Removal must use at most one move assignment and avoid self-move at every storage size");
                check(ecs::SparseSetTestAccess::invariants_hold(bounded) &&
                      !bounded.has(entity_at(removed_position)),
                      "Bounded removal must clear the old handle and preserve mappings");
                for (std::size_t i = 0; i < count; ++i) {
                    if (i != removed_position) {
                        check(bounded.get(entity_at(i)).value == static_cast<int>(i),
                              "Swap-and-pop must preserve every remaining full handle and value");
                    }
                }

                if (removed_position != count - 1) {
                    // Remove the entity just relocated from the former last slot.
                    moves = {};
                    bounded.remove(entity_at(count - 1));
                    check(!bounded.has(entity_at(count - 1)) &&
                          ecs::SparseSetTestAccess::invariants_hold(bounded) &&
                          moves.assignments <= 1 && moves.constructions == 0 && moves.self_assignments == 0,
                          "A relocated entity must be removable through its updated mapping with bounded work");
                }
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "Sparse storage test failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
