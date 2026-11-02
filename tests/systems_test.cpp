#include <ecs/components.hpp>
#include <ecs/registry.hpp>
#include <ecs/systems.hpp>

#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <vector>

static_assert(std::is_constructible_v<ecs::GravitySystem, float>);
static_assert(!std::is_convertible_v<float, ecs::GravitySystem>);

namespace {

void check(bool condition, const char* description) {
    if (!condition) {
        throw std::runtime_error(description);
    }
}

struct BoundaryCase {
    const char* description;
    ecs::Position position;
    ecs::Velocity velocity;
    ecs::Position expected_position;
    ecs::Velocity expected_velocity;
};

} // namespace

int main() {
    try {
        ecs::MovementSystem movement;
        ecs::Registry empty;
        movement.update(empty, 0.5f);
        movement.update(empty, 0.0f);

        ecs::Registry registry;
        const auto first = registry.create();
        const auto second = registry.create();
        const auto position_only = registry.create();
        const auto velocity_only = registry.create();
        const auto componentless = registry.create();

        registry.add<ecs::Position>(first, {10.0f, 20.0f});
        registry.add<ecs::Velocity>(first, {2.0f, -4.0f});
        registry.add<ecs::Position>(second, {-5.0f, 7.0f});
        registry.add<ecs::Velocity>(second, {-6.0f, 8.0f});
        registry.add<ecs::Position>(position_only, {50.0f, 60.0f});
        registry.add<ecs::Velocity>(velocity_only, {12.0f, 13.0f});

        movement.update(registry, 0.5f);
        check(registry.get<ecs::Position>(first).x == 11.0f &&
              registry.get<ecs::Position>(first).y == 18.0f &&
              registry.get<ecs::Position>(second).x == -8.0f &&
              registry.get<ecs::Position>(second).y == 11.0f,
              "Movement must scale positive and negative velocity by elapsed seconds on both axes");
        check(registry.get<ecs::Velocity>(first).x == 2.0f &&
              registry.get<ecs::Velocity>(first).y == -4.0f &&
              registry.get<ecs::Velocity>(second).x == -6.0f &&
              registry.get<ecs::Velocity>(second).y == 8.0f,
              "Movement must leave velocity unchanged");
        check(registry.get<ecs::Position>(position_only).x == 50.0f &&
              registry.get<ecs::Position>(position_only).y == 60.0f &&
              !registry.has<ecs::Velocity>(position_only),
              "Movement must leave Position-only entities unchanged");
        check(registry.get<ecs::Velocity>(velocity_only).x == 12.0f &&
              registry.get<ecs::Velocity>(velocity_only).y == 13.0f &&
              !registry.has<ecs::Position>(velocity_only),
              "Movement must leave Velocity-only entities unchanged");
        check(!registry.has<ecs::Position>(componentless) && !registry.has<ecs::Velocity>(componentless),
              "Movement must not add components to an empty entity");

        movement.update(registry, 0.0f);
        check(registry.get<ecs::Position>(first).x == 11.0f &&
              registry.get<ecs::Position>(first).y == 18.0f &&
              registry.get<ecs::Position>(second).x == -8.0f &&
              registry.get<ecs::Position>(second).y == 11.0f,
              "A zero timestep must not move entities");

        ecs::Registry split;
        const auto split_entity = split.create();
        split.add<ecs::Position>(split_entity, {10.0f, 20.0f});
        split.add<ecs::Velocity>(split_entity, {2.0f, -4.0f});
        movement.update(split, 0.25f);
        movement.update(split, 0.25f);
        check(split.get<ecs::Position>(split_entity).x == 11.0f &&
              split.get<ecs::Position>(split_entity).y == 18.0f,
              "Two quarter-second constant-velocity updates must match a half-second update");

        ecs::Registry fixed;
        const auto fixed_entity = fixed.create();
        fixed.add<ecs::Position>(fixed_entity, {0.0f, 0.0f});
        fixed.add<ecs::Velocity>(fixed_entity, {3.0f, -6.0f});
        const float dt = 1.0f / 60.0f;
        for (int step = 0; step < 60; ++step) {
            movement.update(fixed, dt);
        }
        const auto& after_second = fixed.get<ecs::Position>(fixed_entity);
        check(std::abs(after_second.x - 3.0f) < 0.0001f &&
              std::abs(after_second.y + 6.0f) < 0.0001f,
              "Sixty fixed updates must represent one second of movement within float rounding tolerance");

        ecs::GravitySystem gravity{-10.0f};
        gravity.update(empty, 0.5f);
        ecs::Registry falling;
        const auto falling_body = falling.create();
        const auto velocity_without_position = falling.create();
        const auto stationary_position = falling.create();
        falling.add<ecs::Position>(falling_body, {10.0f, 20.0f});
        falling.add<ecs::Velocity>(falling_body, {2.0f, 4.0f});
        falling.add<ecs::Velocity>(velocity_without_position, {-3.0f, -1.0f});
        falling.add<ecs::Position>(stationary_position, {50.0f, 60.0f});

        gravity.update(falling, 0.5f);
        check(falling.get<ecs::Velocity>(falling_body).x == 2.0f &&
              falling.get<ecs::Velocity>(falling_body).y == -1.0f &&
              falling.get<ecs::Velocity>(velocity_without_position).x == -3.0f &&
              falling.get<ecs::Velocity>(velocity_without_position).y == -6.0f,
              "Gravity must scale configured acceleration by seconds and leave horizontal velocity unchanged");
        check(falling.get<ecs::Position>(falling_body).x == 10.0f &&
              falling.get<ecs::Position>(falling_body).y == 20.0f &&
              falling.get<ecs::Position>(stationary_position).x == 50.0f &&
              falling.get<ecs::Position>(stationary_position).y == 60.0f &&
              !falling.has<ecs::Velocity>(stationary_position) &&
              !falling.has<ecs::Position>(velocity_without_position),
              "Gravity must require Velocity only and neither move entities nor add missing components");

        gravity.update(falling, 0.0f);
        ecs::GravitySystem zero_gravity{0.0f};
        zero_gravity.update(falling, 1.0f);
        check(falling.get<ecs::Velocity>(falling_body).y == -1.0f &&
              falling.get<ecs::Velocity>(velocity_without_position).y == -6.0f,
              "Zero elapsed time or zero acceleration must leave velocities unchanged");
        ecs::GravitySystem positive_gravity{8.0f};
        positive_gravity.update(falling, 0.25f);
        check(falling.get<ecs::Velocity>(falling_body).x == 2.0f &&
              falling.get<ecs::Velocity>(falling_body).y == 1.0f &&
              falling.get<ecs::Velocity>(velocity_without_position).y == -4.0f,
              "Separate gravity instances must use their own acceleration magnitude and sign");

        ecs::Registry gravity_steps;
        const auto accelerated = gravity_steps.create();
        gravity_steps.add<ecs::Velocity>(accelerated, {1.0f, 0.0f});
        ecs::GravitySystem steady_gravity{-6.0f};
        for (int step = 0; step < 60; ++step) {
            steady_gravity.update(gravity_steps, dt);
        }
        check(gravity_steps.get<ecs::Velocity>(accelerated).x == 1.0f &&
              std::abs(gravity_steps.get<ecs::Velocity>(accelerated).y + 6.0f) < 0.0001f,
              "Sixty fixed gravity steps must represent one second of acceleration within float tolerance");

        ecs::Registry movement_first;
        const auto explicit_step = movement_first.create();
        movement_first.add<ecs::Position>(explicit_step, {0.0f, 0.0f});
        movement_first.add<ecs::Velocity>(explicit_step, {0.0f, 0.0f});
        movement.update(movement_first, 0.5f);
        gravity.update(movement_first, 0.5f);
        check(movement_first.get<ecs::Position>(explicit_step).y == 0.0f &&
              movement_first.get<ecs::Velocity>(explicit_step).y == -5.0f,
              "Movement before gravity must use the velocity from the start of the step");

        ecs::Registry gravity_first;
        const auto accelerated_step = gravity_first.create();
        gravity_first.add<ecs::Position>(accelerated_step, {0.0f, 0.0f});
        gravity_first.add<ecs::Velocity>(accelerated_step, {0.0f, 0.0f});
        gravity.update(gravity_first, 0.5f);
        movement.update(gravity_first, 0.5f);
        check(gravity_first.get<ecs::Position>(accelerated_step).y == -2.5f &&
              gravity_first.get<ecs::Velocity>(accelerated_step).y == -5.0f,
              "Gravity before movement must use the newly accelerated velocity for position");

        const std::array<std::array<float, 4>, 3> valid_bounds{{
            {0.0f, 100.0f, 0.0f, 100.0f},
            {-100.0f, -1.0f, -50.0f, -2.0f},
            {-10.0f, 20.0f, -30.0f, 40.0f},
        }};
        for (const auto& bounds : valid_bounds) {
            ecs::BoundarySystem boundary{bounds[0], bounds[1], bounds[2], bounds[3]};
            (void)boundary;
        }

        const float infinity = std::numeric_limits<float>::infinity();
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const std::array<std::array<float, 4>, 8> invalid_bounds{{
            {0.0f, 0.0f, 0.0f, 100.0f},
            {100.0f, 0.0f, 0.0f, 100.0f},
            {0.0f, 100.0f, 5.0f, 5.0f},
            {0.0f, 100.0f, 10.0f, 0.0f},
            {nan, 100.0f, 0.0f, 100.0f},
            {0.0f, infinity, 0.0f, 100.0f},
            {0.0f, 100.0f, -infinity, 100.0f},
            {0.0f, 100.0f, 0.0f, nan},
        }};
        for (const auto& bounds : invalid_bounds) {
            bool rejected = false;
            try {
                ecs::BoundarySystem boundary{bounds[0], bounds[1], bounds[2], bounds[3]};
                (void)boundary;
            } catch (const std::invalid_argument&) {
                rejected = true;
            }
            check(rejected, "Boundary construction must reject non-finite, reversed, and zero-sized bounds");
        }

        const BoundaryCase boundary_cases[] = {
            {"Minimum x correction", {-5.0f, 0.0f}, {-3.0f, 4.0f}, {0.0f, 0.0f}, {3.0f, 4.0f}},
            {"Maximum x correction", {105.0f, 0.0f}, {3.0f, 4.0f}, {100.0f, 0.0f}, {-3.0f, 4.0f}},
            {"Minimum y correction", {50.0f, -55.0f}, {3.0f, -4.0f}, {50.0f, -50.0f}, {3.0f, 4.0f}},
            {"Maximum y correction", {50.0f, 55.0f}, {3.0f, 4.0f}, {50.0f, 50.0f}, {3.0f, -4.0f}},
            {"Minimum x already-inward velocity", {-5.0f, 0.0f}, {3.0f, -4.0f}, {0.0f, 0.0f}, {3.0f, -4.0f}},
            {"Maximum x already-inward velocity", {105.0f, 0.0f}, {-3.0f, 4.0f}, {100.0f, 0.0f}, {-3.0f, 4.0f}},
            {"Minimum y already-inward velocity", {50.0f, -55.0f}, {-3.0f, 4.0f}, {50.0f, -50.0f}, {-3.0f, 4.0f}},
            {"Maximum y already-inward velocity", {50.0f, 55.0f}, {3.0f, -4.0f}, {50.0f, 50.0f}, {3.0f, -4.0f}},
            {"Minimum x/y corner", {-5.0f, -55.0f}, {-3.0f, -4.0f}, {0.0f, -50.0f}, {3.0f, 4.0f}},
            {"Minimum x / maximum y corner", {-5.0f, 55.0f}, {-3.0f, 4.0f}, {0.0f, 50.0f}, {3.0f, -4.0f}},
            {"Maximum x / minimum y corner", {105.0f, -55.0f}, {3.0f, -4.0f}, {100.0f, -50.0f}, {-3.0f, 4.0f}},
            {"Maximum x/y corner", {105.0f, 55.0f}, {3.0f, 4.0f}, {100.0f, 50.0f}, {-3.0f, -4.0f}},
            {"Interior values stay unchanged", {25.0f, 10.0f}, {-3.0f, 4.0f}, {25.0f, 10.0f}, {-3.0f, 4.0f}},
            {"Exact minimum edges stay unchanged", {0.0f, -50.0f}, {-3.0f, -4.0f}, {0.0f, -50.0f}, {-3.0f, -4.0f}},
            {"Exact maximum edges stay unchanged", {100.0f, 50.0f}, {3.0f, 4.0f}, {100.0f, 50.0f}, {3.0f, 4.0f}},
            {"Zero velocity stays zero", {105.0f, -55.0f}, {0.0f, 0.0f}, {100.0f, -50.0f}, {0.0f, 0.0f}},
            {"Large overshoot clamps to the edges", {-1000.0f, 2000.0f}, {-7.0f, 8.0f}, {0.0f, 50.0f}, {7.0f, -8.0f}},
        };
        ecs::BoundarySystem boundary{0.0f, 100.0f, -50.0f, 50.0f};
        boundary.update(empty);
        ecs::Registry bouncing;
        std::vector<ecs::Entity> boundary_entities;
        for (const auto& test : boundary_cases) {
            const auto entity = bouncing.create();
            bouncing.add<ecs::Position>(entity, test.position);
            bouncing.add<ecs::Velocity>(entity, test.velocity);
            boundary_entities.push_back(entity);
        }
        const auto outside_position_only = bouncing.create();
        const auto outside_velocity_only = bouncing.create();
        const auto empty_boundary_entity = bouncing.create();
        bouncing.add<ecs::Position>(outside_position_only, {105.0f, 55.0f});
        bouncing.add<ecs::Velocity>(outside_velocity_only, {-3.0f, -4.0f});

        auto check_boundary_results = [&] {
            std::size_t index = 0;
            for (const auto& test : boundary_cases) {
                const auto& position = bouncing.get<ecs::Position>(boundary_entities[index]);
                const auto& velocity = bouncing.get<ecs::Velocity>(boundary_entities[index]);
                check(position.x == test.expected_position.x && position.y == test.expected_position.y &&
                      velocity.x == test.expected_velocity.x && velocity.y == test.expected_velocity.y,
                      test.description);
                ++index;
            }
        };
        boundary.update(bouncing);
        check_boundary_results();
        boundary.update(bouncing);
        check_boundary_results();
        check(bouncing.get<ecs::Position>(outside_position_only).x == 105.0f &&
              bouncing.get<ecs::Position>(outside_position_only).y == 55.0f &&
              !bouncing.has<ecs::Velocity>(outside_position_only) &&
              bouncing.get<ecs::Velocity>(outside_velocity_only).x == -3.0f &&
              bouncing.get<ecs::Velocity>(outside_velocity_only).y == -4.0f &&
              !bouncing.has<ecs::Position>(outside_velocity_only) &&
              !bouncing.has<ecs::Position>(empty_boundary_entity) &&
              !bouncing.has<ecs::Velocity>(empty_boundary_entity),
              "Boundary correction must require both components and preserve nonmatches");

        ecs::Registry rebound;
        const auto projectile = rebound.create();
        rebound.add<ecs::Position>(projectile, {95.0f, 0.0f});
        rebound.add<ecs::Velocity>(projectile, {20.0f, 0.0f});
        movement.update(rebound, 0.5f);
        boundary.update(rebound);
        check(rebound.get<ecs::Position>(projectile).x == 100.0f &&
              rebound.get<ecs::Velocity>(projectile).x == -20.0f,
              "Boundary correction after movement must clamp and point velocity inward");
        movement.update(rebound, 0.5f);
        boundary.update(rebound);
        check(rebound.get<ecs::Position>(projectile).x == 90.0f &&
              rebound.get<ecs::Velocity>(projectile).x == -20.0f,
              "The next movement step must use the reflected velocity without flipping it again");
        ecs::LifetimeSystem lifetime;
        lifetime.update(empty, 0.25f);
        lifetime.update(empty, 0.0f);

        ecs::Registry aging;
        const std::array<float, 5> initial_lifetimes{0.25f, 0.5f, 0.125f, 2.0f, 0.25f};
        std::vector<ecs::Entity> aging_entities;
        for (const auto remaining : initial_lifetimes) {
            const auto entity = aging.create();
            aging.add<ecs::Lifetime>(entity, {remaining});
            aging.add<ecs::Position>(entity, {10.0f, 20.0f});
            aging.add<ecs::Velocity>(entity, {3.0f, 4.0f});
            aging_entities.push_back(entity);
        }
        const auto permanent = aging.create();
        aging.add<ecs::Position>(permanent, {30.0f, 40.0f});
        const auto lifetime_only = aging.create();
        aging.add<ecs::Lifetime>(lifetime_only, {0.125f});
        lifetime.update(aging, 0.25f);
        for (const std::size_t index : {0U, 2U, 4U}) {
            const auto entity = aging_entities[index];
            check(!aging.has<ecs::Lifetime>(entity) && !aging.has<ecs::Position>(entity) &&
                  !aging.has<ecs::Velocity>(entity),
                  "Exact-zero and overshot lifetimes must destroy the entity and all its components");
        }
        check(!aging.has<ecs::Lifetime>(lifetime_only),
              "Lifetime expiry must not require Position or Velocity");
        check(aging.get<ecs::Lifetime>(aging_entities[1]).remaining == 0.25f &&
              aging.get<ecs::Lifetime>(aging_entities[3]).remaining == 1.75f,
              "Every surviving lifetime must decrease exactly once despite neighboring expirations");
        check(aging.get<ecs::Position>(aging_entities[1]).x == 10.0f &&
              aging.get<ecs::Velocity>(aging_entities[1]).y == 4.0f &&
              aging.get<ecs::Position>(permanent).x == 30.0f,
              "Lifetime updates must preserve surviving component values and entities without Lifetime");
        int aging_count = 0;
        aging.each_entity<ecs::Lifetime>([&](ecs::Entity, ecs::Lifetime&) { ++aging_count; });
        check(aging_count == 2, "All expired handles must be removed after the query");

        const auto renewed = aging.create();
        bool recycled_expired_slot = renewed.index == lifetime_only.index && renewed != lifetime_only;
        for (const std::size_t index : {0U, 2U, 4U}) {
            recycled_expired_slot = recycled_expired_slot ||
                (renewed.index == aging_entities[index].index && renewed != aging_entities[index]);
        }
        check(recycled_expired_slot && !aging.has<ecs::Lifetime>(renewed) &&
              !aging.has<ecs::Position>(renewed) && !aging.has<ecs::Velocity>(renewed),
              "Expiry must free an entity slot with a new generation and no inherited components");
        aging.add<ecs::Position>(renewed, {50.0f, 60.0f});
        lifetime.update(aging, 0.0f);
        check(aging.get<ecs::Lifetime>(aging_entities[1]).remaining == 0.25f &&
              aging.get<ecs::Lifetime>(aging_entities[3]).remaining == 1.75f &&
              aging.has<ecs::Position>(renewed),
              "Zero time must preserve positive lifetimes and must not replay old deletions");
        lifetime.update(aging, 0.25f);
        check(!aging.has<ecs::Lifetime>(aging_entities[1]) &&
              aging.get<ecs::Lifetime>(aging_entities[3]).remaining == 1.5f,
              "A later update must expire the next entity and continue the surviving countdown");
        lifetime.update(aging, 1.5f);
        lifetime.update(aging, 0.25f);
        check(!aging.has<ecs::Lifetime>(aging_entities[3]) &&
              aging.has<ecs::Position>(permanent) && aging.has<ecs::Position>(renewed),
              "The final expiry and subsequent empty query must preserve unrelated entities");

        ecs::Registry already_expired;
        const auto zero_lifetime = already_expired.create();
        const auto negative_lifetime = already_expired.create();
        already_expired.add<ecs::Lifetime>(zero_lifetime, {});
        already_expired.add<ecs::Lifetime>(negative_lifetime, {-1.0f});
        lifetime.update(already_expired, 0.0f);
        check(!already_expired.has<ecs::Lifetime>(zero_lifetime) &&
              !already_expired.has<ecs::Lifetime>(negative_lifetime),
              "Already nonpositive lifetimes must expire even with zero elapsed time");

        ecs::Registry independent;
        const auto independent_entity = independent.create();
        independent.add<ecs::Lifetime>(independent_entity, {1.0f});
        lifetime.update(independent, 0.25f);
        check(independent.get<ecs::Lifetime>(independent_entity).remaining == 0.75f,
              "Reusing a system across registries must not replay another registry's expired handles");
    } catch (const std::exception& error) {
        std::cerr << "System update test failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
