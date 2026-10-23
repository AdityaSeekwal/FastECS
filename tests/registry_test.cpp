#include <ecs/registry.hpp>
#include <ecs/components.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

namespace ecs {
struct RegistryTestAccess {
    static std::size_t storage_count(const Registry& registry) {
        return registry.storages_.size();
    }
};
} // namespace ecs

namespace {
struct Health { int value; };
struct Unregistered { int value; };

struct OwnedResource {
    int value;
    int& destructions;
    OwnedResource(int initial, int& count) : value{initial}, destructions{count} {}
    ~OwnedResource() { ++destructions; }
};
} // namespace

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

        using Access = ecs::RegistryTestAccess;
        ecs::Registry generic;
        const ecs::Registry& const_generic = generic;
        const auto a = generic.create();
        const auto b = generic.create();
        check(Access::storage_count(generic) == 0, "Entity creation must not register component storage");
        check(!const_generic.has<Health>(a), "Unregistered Health must report absence");
        generic.remove<Health>(a);
        bool no_health_storage = false;
        try {
            (void)generic.get<Health>(a);
        } catch (const std::out_of_range&) {
            no_health_storage = true;
        }
        check(no_health_storage && Access::storage_count(generic) == 0,
              "has/get/remove must not register missing storage");
        bool invalid_add = false;
        try {
            generic.add<Unregistered>({a.index, a.generation + 1}, {10});
        } catch (const std::invalid_argument&) {
            invalid_add = true;
        }
        check(invalid_add && Access::storage_count(generic) == 0,
              "Invalid add must validate the handle before creating storage");

        generic.add<Health>(a, {100});
        generic.add<Health>(b, {200});
        check(Access::storage_count(generic) == 1 && generic.get<Health>(a).value == 100 &&
              generic.get<Health>(b).value == 200, "One custom storage must be reused across entities");
        generic.get<Health>(a).value = 90;
        check_duplicate([&] { generic.add<Health>(a, {999}); });
        check(generic.get<Health>(a).value == 90, "Duplicate custom add must preserve its value");

        generic.remove<Health>(a);
        generic.remove<Health>(a);
        check(!const_generic.has<Health>(a) && generic.get<Health>(b).value == 200,
              "Custom removal must preserve other entities");
        bool no_health_component = false;
        try {
            (void)generic.get<Health>(a);
        } catch (const std::out_of_range&) {
            no_health_component = true;
        }
        check(no_health_component && Access::storage_count(generic) == 1,
              "Missing component in registered storage must throw without changing registration");
        generic.add<Health>(a, {80});
        check(!const_generic.has<Unregistered>(a), "Another unregistered type must remain absent");
        generic.remove<Unregistered>(a);
        bool still_unregistered = false;
        try {
            (void)generic.get<Unregistered>(a);
        } catch (const std::out_of_range&) {
            still_unregistered = true;
        }
        check(still_unregistered && Access::storage_count(generic) == 1,
              "Queries for another type must not create a second storage");

        int resource_destructions = 0;
        {
            ecs::Registry resources;
            const auto entity = resources.create();
            resources.add<Health>(entity, {10});
            resources.add<ecs::Position>(entity, {1.0f, 2.0f});
            auto owner = std::make_unique<OwnedResource>(42, resource_destructions);
            resources.add(entity, std::move(owner));
            check(!owner && resources.get<std::unique_ptr<OwnedResource>>(entity)->value == 42,
                  "Generic add must transfer move-only component ownership");
            check(Access::storage_count(resources) == 3, "Three component types must own three storages");
            resources.destroy(entity);
            check(resource_destructions == 1 && !resources.has<Health>(entity) &&
                  !resources.has<ecs::Position>(entity) &&
                  !resources.has<std::unique_ptr<OwnedResource>>(entity),
                  "Generic destroy must clean up all registered types and release owned resources");
            resources.destroy(entity);
            check(resource_destructions == 1, "Repeated destroy must not release a resource twice");
            const auto reused_entity = resources.create();
            check(reused_entity.index == entity.index && reused_entity.generation == entity.generation + 1,
                  "Custom component cleanup must precede slot reuse");
            resources.add<Health>(reused_entity, {20});
            resources.add(reused_entity, std::make_unique<OwnedResource>(7, resource_destructions));
            resources.remove<std::unique_ptr<OwnedResource>>(entity);
            resources.destroy(entity);
            check(resources.get<Health>(reused_entity).value == 20 &&
                  resources.get<std::unique_ptr<OwnedResource>>(reused_entity)->value == 7 &&
                  resource_destructions == 1, "Stale operations must preserve replacement resources");
            const auto another_entity = resources.create();
            resources.add(another_entity, std::make_unique<OwnedResource>(8, resource_destructions));
            resources.remove<std::unique_ptr<OwnedResource>>(another_entity);
            check(resource_destructions == 2, "Generic remove must release an owned resource exactly once");
        }
        check(resource_destructions == 3, "Registry destruction must release remaining generic storage resources");
    } catch (const std::exception& error) {
        std::cerr << "Unexpected registry exception: " << error.what() << '\n';
        return 1;
    }

    return failures == 0 ? 0 : 1;
}
