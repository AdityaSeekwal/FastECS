#include <ecs/components.hpp>
#include <ecs/registry.hpp>

#include <array>
#include <cstddef>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ecs {
struct RegistryTestAccess {
    static std::size_t storage_count(const Registry& registry) {
        return registry.storages_.size();
    }
};
} // namespace ecs

namespace {

void check(bool condition, const char* description) {
    if (!condition) {
        throw std::runtime_error(description);
    }
}

void increment_y(ecs::Position& position) {
    position.y += 1.0f;
}

struct CallbackFailure {};

struct RemovalCandidate {
    bool remove;
};

struct Mass { float value; };
struct Unregistered { int value; };

} // namespace

int main() {
    try {
        using Access = ecs::RegistryTestAccess;
        ecs::Registry empty;
        int empty_calls = 0;
        empty.each<ecs::Position>([&](ecs::Position&) { ++empty_calls; });
        check(empty_calls == 0 && Access::storage_count(empty) == 0,
              "Missing query storage must produce no callbacks or registration");
        const auto velocity_only = empty.create();
        empty.add<ecs::Velocity>(velocity_only, {1.0f, 2.0f});
        empty.each<ecs::Position>([&](ecs::Position&) { ++empty_calls; });
        check(empty_calls == 0 && Access::storage_count(empty) == 1,
              "Querying a missing type must preserve other registered storage");

        ecs::Registry registry;
        const std::array<ecs::Entity, 3> entities{
            registry.create(), registry.create(), registry.create()
        };
        const auto unrelated = registry.create();
        const auto componentless = registry.create();
        (void)componentless;
        for (std::size_t i = 0; i < entities.size(); ++i) {
            registry.add<ecs::Position>(entities[i],
                                        {static_cast<float>(i), 10.0f * static_cast<float>(i + 1)});
        }
        registry.add<ecs::Velocity>(unrelated, {7.0f, 8.0f});

        std::array<int, 3> visits{};
        registry.each<ecs::Position>([&](ecs::Position& position) {
            const auto id = static_cast<std::size_t>(position.x);
            check(id < entities.size(), "Query must pass an expected component");
            ++visits[id];
            check(&position == &registry.get<ecs::Position>(entities[id]),
                  "Query must pass a reference to the stored component");
            position.y += 5.0f;
        });
        check(visits == std::array<int, 3>{1, 1, 1},
              "Query must visit each matching entity exactly once, without relying on order");
        for (std::size_t i = 0; i < entities.size(); ++i) {
            check(registry.get<ecs::Position>(entities[i]).y == 10.0f * static_cast<float>(i + 1) + 5.0f,
                  "Query field updates must persist in storage");
        }
        check(!registry.has<ecs::Position>(unrelated) &&
              registry.get<ecs::Velocity>(unrelated).x == 7.0f && Access::storage_count(registry) == 2,
              "Query must skip other component types and avoid storage registration");

        registry.remove<ecs::Position>(entities[1]);
        registry.destroy(entities[0]);
        const auto replacement = registry.create();
        check(replacement.index == entities[0].index && replacement.generation != entities[0].generation,
              "Query fixture must exercise a recycled entity index");
        registry.add<ecs::Position>(replacement, {3.0f, 40.0f});
        std::array<int, 4> survivors{};
        registry.each<ecs::Position>([&](ecs::Position& position) {
            const auto id = static_cast<std::size_t>(position.x);
            check(id < survivors.size(), "Query after recycling must pass a current component");
            ++survivors[id];
        });
        check(survivors == std::array<int, 4>{0, 0, 1, 1},
              "Queries must reflect removal, swap-and-pop, destruction, and replacement generations");
        registry.remove<ecs::Position>(entities[2]);
        registry.destroy(replacement);
        int retained_empty_calls = 0;
        registry.each<ecs::Position>([&](ecs::Position&) { ++retained_empty_calls; });
        check(retained_empty_calls == 0 && Access::storage_count(registry) == 2,
              "Registered but empty storage must produce no callbacks");

        ecs::Registry callable_registry;
        const auto first = callable_registry.create();
        const auto second = callable_registry.create();
        callable_registry.add<ecs::Position>(first, {1.0f, 10.0f});
        callable_registry.add<ecs::Position>(second, {2.0f, 20.0f});
        int callback_calls = 0;
        auto move_only_callback = [owned = std::make_unique<int>(0), &callback_calls](ecs::Position& position) mutable {
            ++*owned;
            ++callback_calls;
            position.x += 1.0f;
        };
        callable_registry.each<ecs::Position>(move_only_callback);
        callable_registry.each<ecs::Position>(std::move(move_only_callback));
        check(callback_calls == 4 && callable_registry.get<ecs::Position>(first).x == 3.0f &&
              callable_registry.get<ecs::Position>(second).x == 4.0f,
              "Queries must accept named and rvalue move-only callbacks without copying them");
        callable_registry.each<ecs::Position>(&increment_y);
        check(callable_registry.get<ecs::Position>(first).y == 11.0f &&
              callable_registry.get<ecs::Position>(second).y == 21.0f,
              "Queries must accept ordinary function pointers");
        int generic_calls = 0;
        callable_registry.each<ecs::Position>([&](auto& position) {
            ++generic_calls;
            position.x += 2.0f;
        });
        check(generic_calls == 2 && callable_registry.get<ecs::Position>(first).x == 5.0f,
              "Queries must accept generic lambdas with reference parameters");

        int throwing_calls = 0;
        bool callback_error = false;
        try {
            callable_registry.each<ecs::Position>([&](ecs::Position&) {
                ++throwing_calls;
                throw CallbackFailure{};
            });
        } catch (const CallbackFailure&) {
            callback_error = true;
        }
        check(callback_error && throwing_calls == 1, "Callback exceptions must propagate and stop that query");
        int later_calls = 0;
        callable_registry.each<ecs::Position>([&](ecs::Position&) { ++later_calls; });
        check(later_calls == 2, "A callback exception must leave the registry usable");

        ecs::Registry move_only_values;
        const auto owner = move_only_values.create();
        move_only_values.add(owner, std::make_unique<int>(7));
        move_only_values.each<std::unique_ptr<int>>([](std::unique_ptr<int>& value) { ++*value; });
        check(*move_only_values.get<std::unique_ptr<int>>(owner) == 8,
              "Query must reference move-only components without copying them");

        ecs::Registry deferred;
        const std::array<ecs::Entity, 3> candidates{
            deferred.create(), deferred.create(), deferred.create()
        };
        deferred.add<RemovalCandidate>(candidates[0], {true});
        deferred.add<RemovalCandidate>(candidates[1], {false});
        deferred.add<RemovalCandidate>(candidates[2], {true});
        std::vector<ecs::Entity> pending;
        deferred.each_entity<RemovalCandidate>([&](ecs::Entity entity, RemovalCandidate& candidate) {
            if (candidate.remove) {
                pending.push_back(entity);
            }
        });
        check(pending.size() == 2, "Query must collect structural changes for after iteration");
        for (const auto entity : pending) {
            deferred.destroy(entity);
        }
        int remaining = 0;
        deferred.each_entity<RemovalCandidate>([&](ecs::Entity entity, RemovalCandidate&) {
            ++remaining;
            check(entity == candidates[1], "Deferred destruction must preserve the unselected entity");
        });
        check(remaining == 1 && !deferred.has<RemovalCandidate>(candidates[0]) &&
              !deferred.has<RemovalCandidate>(candidates[2]),
              "Applying queued destruction must update later query membership");

        ecs::Registry multi;
        const std::array<ecs::Entity, 7> mixed{
            multi.create(), multi.create(), multi.create(), multi.create(),
            multi.create(), multi.create(), multi.create()
        };
        // Membership: PVM, PV, PM, VM, P, V, and no components.
        for (const std::size_t i : {0U, 1U, 2U, 4U}) {
            multi.add<ecs::Position>(mixed[i], {static_cast<float>(i), 100.0f + static_cast<float>(i)});
        }
        for (const std::size_t i : {0U, 1U, 3U, 5U}) {
            multi.add<ecs::Velocity>(mixed[i], {10.0f + static_cast<float>(i), 20.0f + static_cast<float>(i)});
        }
        for (const std::size_t i : {0U, 2U, 3U}) {
            multi.add<Mass>(mixed[i], {1.0f + static_cast<float>(i)});
        }

        std::array<int, 7> pair_visits{};
        multi.each<ecs::Position, ecs::Velocity>([&](ecs::Position& position, ecs::Velocity& velocity) {
            const auto id = static_cast<std::size_t>(position.x);
            check(id < mixed.size(), "Pair query must select a known entity");
            ++pair_visits[id];
            check(&position == &multi.get<ecs::Position>(mixed[id]) &&
                  &velocity == &multi.get<ecs::Velocity>(mixed[id]),
                  "Pair query must pass stored references in requested type order");
            position.y += velocity.x;
            velocity.y += 2.0f;
        });
        check(pair_visits == std::array<int, 7>{1, 1, 0, 0, 0, 0, 0},
              "Pair query must visit only the membership intersection exactly once");
        check(multi.get<ecs::Position>(mixed[0]).y == 110.0f &&
              multi.get<ecs::Position>(mixed[1]).y == 112.0f &&
              multi.get<ecs::Velocity>(mixed[0]).y == 22.0f &&
              multi.get<ecs::Velocity>(mixed[1]).y == 23.0f,
              "Pair query must persist updates to both component types");
        check(multi.get<ecs::Position>(mixed[2]).y == 102.0f &&
              multi.get<ecs::Position>(mixed[4]).y == 104.0f &&
              multi.get<ecs::Velocity>(mixed[3]).y == 23.0f &&
              multi.get<ecs::Velocity>(mixed[5]).y == 25.0f,
              "Pair query must preserve nonmatching component values");

        std::array<int, 7> reversed_visits{};
        multi.each<ecs::Velocity, ecs::Position>([&](ecs::Velocity& velocity, ecs::Position& position) {
            const auto id = static_cast<std::size_t>(position.x);
            check(id < mixed.size(), "Reversed pair query must select a known entity");
            ++reversed_visits[id];
            check(&velocity == &multi.get<ecs::Velocity>(mixed[id]) &&
                  &position == &multi.get<ecs::Position>(mixed[id]),
                  "Reversing requested types must reverse the callback reference order");
        });
        check(reversed_visits == pair_visits, "Changing the driving type must preserve the matching entity set");

        int triple_visits = 0;
        multi.each<ecs::Position, ecs::Velocity, Mass>(
            [&](ecs::Position& position, ecs::Velocity& velocity, Mass& mass) {
                ++triple_visits;
                check(position.x == 0.0f && &mass == &multi.get<Mass>(mixed[0]),
                      "Triple query must select only full matches and pass the stored third component");
                position.y += 5.0f;
                velocity.x += mass.value;
                mass.value += 3.0f;
            });
        check(triple_visits == 1 && multi.get<ecs::Position>(mixed[0]).y == 115.0f &&
              multi.get<ecs::Velocity>(mixed[0]).x == 11.0f && multi.get<Mass>(mixed[0]).value == 4.0f,
              "Triple query must update all three referenced values exactly once");
        check(multi.get<Mass>(mixed[2]).value == 3.0f && multi.get<Mass>(mixed[3]).value == 4.0f,
              "Triple query must preserve partial matches");
        int reordered_triples = 0;
        multi.each<Mass, ecs::Position, ecs::Velocity>(
            [&](Mass& mass, ecs::Position& position, ecs::Velocity& velocity) {
                ++reordered_triples;
                check(&mass == &multi.get<Mass>(mixed[0]) && position.x == 0.0f && velocity.x == 11.0f,
                      "Triple callback argument order must follow the requested types");
            });
        check(reordered_triples == 1, "A different triple driving storage must select the same intersection");

        const auto registered_before_missing_queries = Access::storage_count(multi);
        int missing_calls = 0;
        multi.each<ecs::Position, Unregistered>([&](ecs::Position&, Unregistered&) { ++missing_calls; });
        multi.each<ecs::Position, ecs::Velocity, Unregistered>(
            [&](ecs::Position&, ecs::Velocity&, Unregistered&) { ++missing_calls; });
        multi.each<Unregistered, ecs::Position>([&](Unregistered&, ecs::Position&) { ++missing_calls; });
        check(missing_calls == 0 && Access::storage_count(multi) == registered_before_missing_queries,
              "Missing first, secondary, or third storage must yield no callbacks or registration");

        for (const std::size_t i : {0U, 2U, 3U}) {
            multi.remove<Mass>(mixed[i]);
        }
        int empty_secondary_calls = 0;
        multi.each<ecs::Position, ecs::Velocity, Mass>(
            [&](ecs::Position&, ecs::Velocity&, Mass&) { ++empty_secondary_calls; });
        check(empty_secondary_calls == 0 && Access::storage_count(multi) == registered_before_missing_queries,
              "Registered-empty additional storage must yield no matches without changing registration");

        multi.remove<ecs::Velocity>(mixed[0]);
        multi.destroy(mixed[1]);
        const auto reused = multi.create();
        check(reused.index == mixed[1].index && reused.generation != mixed[1].generation,
              "Multi-query fixture must recycle an index after clearing its components");
        multi.add<ecs::Position>(reused, {6.0f, 60.0f});
        int after_removal_calls = 0;
        multi.each<ecs::Position, ecs::Velocity>([&](ecs::Position&, ecs::Velocity&) { ++after_removal_calls; });
        check(after_removal_calls == 0, "Removed components and old generations must not match later queries");
        multi.add<ecs::Velocity>(reused, {99.0f, 100.0f});
        int replacement_calls = 0;
        multi.each<ecs::Position, ecs::Velocity>([&](auto& position, auto& velocity) {
            ++replacement_calls;
            check(position.x == 6.0f && velocity.x == 99.0f,
                  "Multi-query must reference the current generation's values");
        });
        check(replacement_calls == 1, "A replacement must match only after all requested components are present");

        ecs::Registry disjoint;
        const auto position_only = disjoint.create();
        const auto separate_velocity = disjoint.create();
        disjoint.add<ecs::Position>(position_only, {1.0f, 2.0f});
        disjoint.add<ecs::Velocity>(separate_velocity, {3.0f, 4.0f});
        int disjoint_calls = 0;
        disjoint.each<ecs::Position, ecs::Velocity>([&](ecs::Position&, ecs::Velocity&) { ++disjoint_calls; });
        check(disjoint_calls == 0, "Registered nonempty but disjoint storages must produce no matches");

        move_only_values.add<ecs::Position>(owner, {1.0f, 2.0f});
        move_only_values.each<ecs::Position, std::unique_ptr<int>>(
            [](ecs::Position& position, std::unique_ptr<int>& value) {
                position.x += static_cast<float>(*value);
                ++*value;
            });
        check(move_only_values.get<ecs::Position>(owner).x == 9.0f &&
              *move_only_values.get<std::unique_ptr<int>>(owner) == 9,
              "Additional component arguments must preserve references to move-only values");

        ecs::Registry identified;
        const std::array<ecs::Entity, 3> identified_entities{
            identified.create(), identified.create(), identified.create()
        };
        for (std::size_t i = 0; i < identified_entities.size(); ++i) {
            identified.add<ecs::Position>(identified_entities[i], {static_cast<float>(i), 10.0f});
        }
        identified.add<ecs::Velocity>(identified_entities[0], {2.0f, 3.0f});
        identified.add<ecs::Velocity>(identified_entities[1], {4.0f, 5.0f});
        identified.add<Mass>(identified_entities[0], {6.0f});

        std::array<int, 3> entity_visits{};
        identified.each_entity<ecs::Position>([&](ecs::Entity entity, ecs::Position& position) {
            const auto id = static_cast<std::size_t>(position.x);
            check(id < identified_entities.size() && entity == identified_entities[id],
                  "Entity-aware queries must supply the full matching handle");
            check(&position == &identified.get<ecs::Position>(entity),
                  "Entity-aware queries must supply the actual stored component reference");
            ++entity_visits[id];
            position.y += 1.0f;
            entity.index = std::numeric_limits<std::uint32_t>::max();
            entity.generation = 0;
        });
        check(entity_visits == std::array<int, 3>{1, 1, 1},
              "Entity-aware queries must visit every single-type match exactly once");
        for (const auto entity : identified_entities) {
            check(identified.has<ecs::Position>(entity) && identified.get<ecs::Position>(entity).y == 11.0f,
                  "Modifying a callback's handle copy must not change stored identity; component edits persist");
        }

        std::array<int, 3> entity_pair_visits{};
        identified.each_entity<ecs::Velocity, ecs::Position>(
            [&](ecs::Entity entity, ecs::Velocity& velocity, ecs::Position& position) {
                const auto id = static_cast<std::size_t>(position.x);
                check(id < identified_entities.size() && entity == identified_entities[id] &&
                      &velocity == &identified.get<ecs::Velocity>(entity) &&
                      &position == &identified.get<ecs::Position>(entity),
                      "Entity-aware pair queries must preserve handle association and requested component order");
                ++entity_pair_visits[id];
            });
        check(entity_pair_visits == std::array<int, 3>{1, 1, 0},
              "Entity-aware pair queries must select only the component intersection");
        int entity_triples = 0;
        identified.each_entity<Mass, ecs::Position, ecs::Velocity>(
            [&](ecs::Entity entity, Mass& mass, ecs::Position& position, ecs::Velocity& velocity) {
                ++entity_triples;
                check(entity == identified_entities[0] && &mass == &identified.get<Mass>(entity) &&
                      &position == &identified.get<ecs::Position>(entity) &&
                      &velocity == &identified.get<ecs::Velocity>(entity),
                      "Entity-aware triples must pass handle first, then references in template order");
                mass.value += 1.0f;
            });
        check(entity_triples == 1 && identified.get<Mass>(identified_entities[0]).value == 7.0f,
              "Entity-aware triple updates must persist on the matching entity");

        const auto identified_storage_count = Access::storage_count(identified);
        int missing_entity_calls = 0;
        identified.each_entity<Unregistered>([&](ecs::Entity, Unregistered&) { ++missing_entity_calls; });
        identified.each_entity<ecs::Position, Unregistered>(
            [&](ecs::Entity, ecs::Position&, Unregistered&) { ++missing_entity_calls; });
        check(missing_entity_calls == 0 && Access::storage_count(identified) == identified_storage_count,
              "Entity-aware missing-storage queries must not invoke callbacks or register storage");

        identified.remove<ecs::Position>(identified_entities[1]);
        identified.destroy(identified_entities[0]);
        const auto identified_replacement = identified.create();
        check(identified_replacement.index == identified_entities[0].index &&
              identified_replacement.generation != identified_entities[0].generation,
              "Entity-aware query fixture must recycle a generational slot");
        identified.add<ecs::Position>(identified_replacement, {99.0f, 100.0f});
        int current_entity_calls = 0;
        bool replacement_seen = false;
        bool survivor_seen = false;
        identified.each_entity<ecs::Position>([&](ecs::Entity entity, ecs::Position& position) {
            ++current_entity_calls;
            if (entity == identified_replacement) {
                replacement_seen = true;
                check(position.x == 99.0f, "Replacement handle must accompany its own component");
            } else {
                check(entity == identified_entities[2] && position.x == 2.0f,
                      "Only the surviving old handle may remain in the query");
                survivor_seen = true;
            }
        });
        check(current_entity_calls == 2 && replacement_seen && survivor_seen,
              "Entity-aware queries must report current full handles after removals and recycling");

        int move_only_entity_calls = 0;
        auto entity_callback = [owned = std::make_unique<int>(0), &move_only_entity_calls]
                               (ecs::Entity, ecs::Position&) mutable {
            ++*owned;
            ++move_only_entity_calls;
        };
        identified.each_entity<ecs::Position>(entity_callback);
        identified.each_entity<ecs::Position>(std::move(entity_callback));
        check(move_only_entity_calls == 4,
              "Entity-aware queries must accept named and rvalue move-only callbacks without copying");
        move_only_values.each_entity<ecs::Position, std::unique_ptr<int>>(
            [&](ecs::Entity entity, ecs::Position& position, std::unique_ptr<int>& value) {
                check(entity == owner && &value == &move_only_values.get<std::unique_ptr<int>>(owner),
                      "Entity-aware queries must preserve move-only component references");
                position.y += 1.0f;
                ++*value;
            });
        check(*move_only_values.get<std::unique_ptr<int>>(owner) == 10,
              "Entity-aware updates to move-only values must persist");
    } catch (const std::exception& error) {
        std::cerr << "Component query test failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
