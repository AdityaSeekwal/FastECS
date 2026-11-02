#include <ecs/registry.hpp>
#include <ecs/components.hpp>
#include <ecs/systems.hpp>

#include <iomanip>
#include <iostream>

int main() {
    ecs::Registry registry;
    for (int i = 0; i < 10000; ++i) {
        const auto entity = registry.create();
        registry.add<ecs::Position>(entity, {static_cast<float>(i), 20.0f});
        registry.add<ecs::Color>(entity, {10, 10, 10});
        registry.add<ecs::Velocity>(entity, {100.0f, 10.0f});
        registry.add<ecs::Lifetime>(entity, {i % 2 == 0 ? 2.0f : 1.0f});
    }

    ecs::MovementSystem movement;
    ecs::GravitySystem gravity{-8.0f};
    ecs::LifetimeSystem lifetime;
    constexpr float dt = 0.25f;

    for (int i = 0; i < 4; ++i) {
        movement.update(registry, dt);
        gravity.update(registry, dt);
        lifetime.update(registry, dt);
        int count = 0;
        registry.each<ecs::Lifetime>(
            [&count](const ecs::Lifetime&) {
                ++count;
            }
        );
        std::cout << count << "\n";
        const int expected_count = i < 3 ? 10000 : 5000;
        if (count != expected_count) {
            std::cerr << "Particle count verification failed at step " << i + 1 << "\n";
            return 1;
        }
    }

    int survivors = 0;
    double checksum = 0.0;
    bool survivor_values_match = true;
    registry.each<ecs::Position, ecs::Velocity, ecs::Lifetime>(
        [&survivors, &checksum, &survivor_values_match](
            const ecs::Position& position,
            const ecs::Velocity& velocity,
            const ecs::Lifetime& particle_lifetime) {
            ++survivors;
            checksum += static_cast<double>(position.x) + position.y;
            survivor_values_match = survivor_values_match &&
                position.y == 27.0f && velocity.x == 100.0f &&
                velocity.y == 2.0f && particle_lifetime.remaining == 1.0f;
        }
    );

    std::cout << "Survivors: " << survivors << "\n"
              << "Position checksum: " << std::fixed << std::setprecision(0)
              << checksum << "\n";

    // These inputs and quarter-second steps produce exactly representable values.
    if (survivors != 5000 || checksum != 25630000.0 || !survivor_values_match) {
        std::cerr << "Particle state verification failed\n";
        return 1;
    }
    return 0;
}
