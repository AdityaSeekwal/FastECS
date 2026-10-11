#include <ecs/component_storage.hpp>

#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>

static_assert(ecs::Position{}.x == 0.0f && ecs::Position{}.y == 0.0f);
static_assert(ecs::Velocity{}.x == 0.0f && ecs::Velocity{}.y == 0.0f);

int main() {
    int failures = 0;
    auto check = [&failures](bool condition, const char* description) {
        if (!condition) {
            std::cerr << description << '\n';
            ++failures;
        }
    };

    try {
        ecs::ComponentStorage storage;
        const ecs::ComponentStorage& read_only = storage;
        const ecs::Entity first{3, 1};
        const ecs::Entity equal_first{3, 1};
        const ecs::Entity other{4, 1};
        const ecs::Entity next_generation{3, 2};

        auto check_missing = [&storage, &read_only, &check](ecs::Entity entity) {
            check(!read_only.has(entity), "Missing handle must not have a Position");
            bool out_of_range_observed = false;
            try {
                (void)storage.get(entity);
            } catch (const std::out_of_range&) {
                out_of_range_observed = true;
            }
            check(out_of_range_observed, "Missing get must throw std::out_of_range");
            check(!read_only.has(entity), "Failed get must not insert a component");
        };

        check_missing(first);
        storage.remove(first);
        check_missing(first);

        ecs::Position input{10.0f, 20.0f};
        storage.add(first, input);
        input.x = 99.0f;
        check(read_only.has(equal_first), "Equal handles must find the same component");
        check(storage.get(first).x == 10.0f && storage.get(first).y == 20.0f,
              "Storage must own a copy of the added Position");

        ecs::Position& position = storage.get(equal_first);
        position.x = 15.0f;
        check(storage.get(first).x == 15.0f,
              "Updates through a get reference must change the stored value");

        bool duplicate_observed = false;
        try {
            storage.add(equal_first, {50.0f, 60.0f});
        } catch (const std::out_of_range&) {
            check(false, "Duplicate add must report logic_error, not out_of_range");
        } catch (const std::logic_error&) {
            duplicate_observed = true;
        }
        check(duplicate_observed, "Duplicate add must throw std::logic_error");
        check(storage.get(first).x == 15.0f && storage.get(first).y == 20.0f,
              "Duplicate add must preserve the existing component");

        storage.add(other, {30.0f, 40.0f});
        check_missing(next_generation);
        storage.remove(next_generation);
        check(read_only.has(first), "Removing a different generation must preserve the entry");

        // Standalone storage distinguishes full handles; it does not check liveness.
        storage.add(next_generation, {70.0f, 80.0f});
        check(storage.get(first).x == 15.0f && storage.get(next_generation).x == 70.0f,
              "Different generations at one index must have independent values");

        storage.remove(first);
        check_missing(equal_first);
        storage.remove(first);
        check(storage.get(other).x == 30.0f && storage.get(other).y == 40.0f,
              "Removal must preserve another entity's component");
        check(storage.get(next_generation).x == 70.0f,
              "Repeated removal of an older handle must preserve the newer handle");

        storage.add(first, {1.0f, 2.0f});
        check(storage.get(first).x == 1.0f && storage.get(first).y == 2.0f,
              "An explicitly removed handle can be added again");

        const auto maximum = std::numeric_limits<std::uint32_t>::max();
        const ecs::Entity boundary{maximum, maximum};
        storage.add(boundary, {90.0f, 100.0f});
        check(read_only.has(boundary) && storage.get(boundary).y == 100.0f,
              "Maximum index and generation must work as a map key");
        storage.remove(boundary);
        check_missing(boundary);
    } catch (const std::exception& error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }

    return failures == 0 ? 0 : 1;
}
