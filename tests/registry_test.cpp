#include <ecs/registry.hpp>

#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>

int main() {
    int failures = 0;
    auto check = [&failures](bool condition, const char* description) {
        if (!condition) {
            std::cerr << description << '\n';
            ++failures;
        }
    };

    try {
        ecs::Registry registry;
        const ecs::Registry& read_only = registry;
        auto check_missing = [&registry, &read_only, &check](ecs::Entity entity) {
            check(!read_only.has<ecs::Position>(entity) && !read_only.has<ecs::Velocity>(entity),
                  "Absent or invalid handles must report no components through a const registry");
            bool position_missing = false;
            try {
                (void)registry.get<ecs::Position>(entity);
            } catch (const std::out_of_range&) {
                position_missing = true;
            }
            bool velocity_missing = false;
            try {
                (void)registry.get<ecs::Velocity>(entity);
            } catch (const std::out_of_range&) {
                velocity_missing = true;
            }
            check(position_missing && velocity_missing,
                  "Missing or invalid component get must throw std::out_of_range for both types");
            check(!read_only.has<ecs::Position>(entity) && !read_only.has<ecs::Velocity>(entity),
                  "Failed lookup must not insert a component");
        };
        auto check_rejected_add = [&registry, &check, &check_missing](ecs::Entity entity) {
            bool position_rejected = false;
            try {
                registry.add<ecs::Position>(entity, {10.0f, 20.0f});
            } catch (const std::invalid_argument&) {
                position_rejected = true;
            }
            check(position_rejected, "Invalid Position add must throw std::invalid_argument");
            bool velocity_rejected = false;
            try {
                registry.add<ecs::Velocity>(entity, {2.0f, 3.0f});
            } catch (const std::invalid_argument&) {
                velocity_rejected = true;
            }
            check(velocity_rejected, "Invalid Velocity add must throw std::invalid_argument");
            registry.remove<ecs::Position>(entity);
            registry.remove<ecs::Velocity>(entity);
            check_missing(entity);
        };
        auto check_duplicate = [&check](auto action) {
            bool duplicate_observed = false;
            try {
                action();
            } catch (const std::invalid_argument&) {
                check(false, "A live entity with a duplicate component must not be rejected as invalid");
            } catch (const std::out_of_range&) {
                check(false, "Duplicate add must report logic_error, not out_of_range");
            } catch (const std::logic_error&) {
                duplicate_observed = true;
            }
            check(duplicate_observed, "Duplicate registry add must throw std::logic_error");
        };

        check_rejected_add({0, 1});
        registry.destroy({0, 1});
        const auto first = registry.create();
        const auto second = registry.create();
        check(first.index == 0 && first.generation == 1,
              "Destroying an unknown handle must leave fresh creation unchanged");
        check(first.index != second.index, "Registry must create distinct live slots");

        registry.add<ecs::Position>(first, {10.0f, 20.0f});
        registry.add<ecs::Velocity>(first, {2.0f, 3.0f});
        registry.add<ecs::Position>(second, {30.0f, 40.0f});
        check(read_only.has<ecs::Position>(first) && read_only.has<ecs::Velocity>(first),
              "Const registry lookup must find both added component types");
        check(registry.get<ecs::Position>(first).x == 10.0f &&
              registry.get<ecs::Position>(first).y == 20.0f &&
              registry.get<ecs::Velocity>(first).x == 2.0f &&
              registry.get<ecs::Velocity>(first).y == 3.0f,
              "get must return the values added to the selected storage");
        auto& position = registry.get<ecs::Position>(first);
        auto& velocity = registry.get<ecs::Velocity>(first);
        position.x = 11.0f;
        velocity.y = 4.0f;
        check(registry.get<ecs::Position>(first).x == 11.0f &&
              registry.get<ecs::Velocity>(first).y == 4.0f,
              "Reference updates through registry get must change stored values");
        check_duplicate([&] { registry.add<ecs::Position>(first, {50.0f, 60.0f}); });
        check_duplicate([&] { registry.add<ecs::Velocity>(first, {5.0f, 6.0f}); });
        check(registry.get<ecs::Position>(first).x == 11.0f &&
              registry.get<ecs::Position>(first).y == 20.0f &&
              registry.get<ecs::Velocity>(first).x == 2.0f &&
              registry.get<ecs::Velocity>(first).y == 4.0f,
              "Duplicate add must preserve all fields of the existing components");

        registry.remove<ecs::Position>(first);
        registry.remove<ecs::Position>(first);
        check(!read_only.has<ecs::Position>(first) && read_only.has<ecs::Velocity>(first) &&
              registry.get<ecs::Velocity>(first).x == 2.0f &&
              registry.get<ecs::Velocity>(first).y == 4.0f,
              "Repeated Position removal must preserve Velocity on the same entity");
        bool removed_position_missing = false;
        try {
            (void)registry.get<ecs::Position>(first);
        } catch (const std::out_of_range&) {
            removed_position_missing = true;
        }
        check(removed_position_missing, "Removed Position lookup must throw std::out_of_range");
        registry.add<ecs::Position>(first, {11.0f, 20.0f});
        check(registry.get<ecs::Position>(first).x == 11.0f,
              "Position removal must leave the entity alive for re-addition");

        registry.remove<ecs::Velocity>(first);
        registry.remove<ecs::Velocity>(first);
        check(!read_only.has<ecs::Velocity>(first) && read_only.has<ecs::Position>(first) &&
              registry.get<ecs::Position>(first).y == 20.0f,
              "Repeated Velocity removal must preserve Position on the same entity");
        registry.add<ecs::Velocity>(first, {2.0f, 4.0f});
        check(registry.get<ecs::Velocity>(first).y == 4.0f,
              "Velocity removal must leave the entity alive for re-addition");
        registry.remove<ecs::Velocity>(second);
        registry.remove<ecs::Velocity>(second);
        bool missing_velocity = false;
        try {
            (void)registry.get<ecs::Velocity>(second);
        } catch (const std::out_of_range&) {
            missing_velocity = true;
        }
        check(missing_velocity && !read_only.has<ecs::Velocity>(second) &&
              registry.get<ecs::Position>(second).x == 30.0f,
              "Missing Velocity lookup must not insert it or change Position");
        check_rejected_add({first.index, 0});
        check_rejected_add({first.index, first.generation + 1});
        check_rejected_add({std::numeric_limits<std::uint32_t>::max(), 1});

        registry.destroy({std::numeric_limits<std::uint32_t>::max(), 1});
        registry.destroy({first.index, first.generation + 1});
        const auto third = registry.create();
        registry.remove<ecs::Position>(third);
        registry.remove<ecs::Velocity>(third);
        check_missing(third);
        check(third.index != first.index && third.index != second.index,
              "Unknown or fabricated-generation destruction must not recycle a live slot");

        registry.destroy(first);
        registry.destroy(first);
        check_rejected_add(first);
        const auto replacement = registry.create();
        check(replacement.index == first.index && replacement.generation == first.generation + 1,
              "Registry destruction must recycle the slot with an advanced generation");
        check_missing(replacement);
        check(registry.get<ecs::Position>(second).x == 30.0f &&
              registry.get<ecs::Position>(second).y == 40.0f,
              "Destroying one entity must preserve another entity's component");
        registry.add<ecs::Position>(replacement, {70.0f, 80.0f});
        registry.add<ecs::Velocity>(replacement, {7.0f, 8.0f});
        check_rejected_add(first);

        registry.destroy(first);
        check_duplicate([&] { registry.add<ecs::Position>(replacement, {90.0f, 100.0f}); });
        check_duplicate([&] { registry.add<ecs::Velocity>(replacement, {9.0f, 10.0f}); });
        check(registry.get<ecs::Position>(replacement).x == 70.0f &&
              registry.get<ecs::Velocity>(replacement).y == 8.0f,
              "Stale operations must preserve replacement component values");
        const auto fresh = registry.create();
        check(fresh.index != replacement.index,
              "Destroying a stale handle must preserve the replacement entity");

        registry.destroy(replacement);
        registry.destroy(replacement);
        const auto next = registry.create();
        const auto another = registry.create();
        check(next.index == replacement.index && next.generation == replacement.generation + 1,
              "Registry must reuse a valid destroyed replacement");
        check(next.index != another.index,
              "Repeated destruction must not create duplicate reusable indices");
        check(registry.get<ecs::Position>(second).x == 30.0f &&
              registry.get<ecs::Position>(second).y == 40.0f,
              "Component removal and recycling must preserve other entities' values");
    } catch (const std::exception& error) {
        std::cerr << "Unexpected registry exception: " << error.what() << '\n';
        return 1;
    }

    return failures == 0 ? 0 : 1;
}
