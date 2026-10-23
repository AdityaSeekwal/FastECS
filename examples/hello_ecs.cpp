#include <ecs/registry.hpp>
#include <ecs/components.hpp>
#include <iostream>

int main() {
    ecs::Registry registry;
    const auto entity = registry.create();
    registry.add<ecs::Position>(entity, {10.0f, 20.0f});
    registry.add<ecs::Velocity>(entity, {1.0f, 2.0f});
    registry.remove<ecs::Velocity>(entity);
    std::cout << std::boolalpha;
    std::cout << registry.has<ecs::Position>(entity) << "\n";
    std::cout << registry.has<ecs::Velocity>(entity) << "\n";
    registry.destroy(entity);
    std::cout << registry.has<ecs::Position>(entity) << "\n";
    const auto replacement = registry.create();
    std::cout << entity.index << "\n";
    std::cout << replacement.index << "\n";
    std::cout << entity.generation << "\n";
    std::cout << replacement.generation << "\n";
    registry.add<ecs::Position>(replacement, {30.0f, 40.0f});
    registry.destroy(entity);
    std::cout << "Replacement Has Position : " << registry.has<ecs::Position>(replacement) << "\n";
    const auto& position = registry.get<ecs::Position>(replacement);
    std::cout << "Replacement's Position is : " << position.x << ", " << position.y << '\n';
}
