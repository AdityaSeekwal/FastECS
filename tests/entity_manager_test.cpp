#include <ecs/entity_manager.hpp>

#include <exception>
#include <iostream>
#include <limits>

int main() {
    int failures = 0;

    // Catch each unexpected exception so all liveness cases get checked.
    auto check_alive = [&failures](const ecs::EntityManager& manager,
                                  ecs::Entity entity, bool expected,
                                  const char* description) {
        try {
            if (manager.is_alive(entity) != expected) {
                std::cerr << description << ": wrong liveness result\n";
                ++failures;
            }
        } catch (const std::exception& error) {
            std::cerr << description << ": unexpected exception: "
                      << error.what() << '\n';
            ++failures;
        }
    };

    auto check_destroy = [&failures, &check_alive](ecs::EntityManager& manager,
                                                  ecs::Entity entity,
                                                  const char* description) {
        try {
            manager.destroy(entity);
        } catch (const std::exception& error) {
            std::cerr << description << ": unexpected exception: "
                      << error.what() << '\n';
            ++failures;
        }
        check_alive(manager, entity, false, description);
    };

    ecs::EntityManager manager;
    check_alive(manager, 0, false, "Empty manager, ID 0");
    check_destroy(manager, 0, "Destroy ID 0 in an empty manager");

    const auto first = manager.create();
    const auto second = manager.create();
    if (first == second) {
        std::cerr << "Two creations must produce distinct IDs\n";
        ++failures;
    }

    check_alive(manager, first, true, "First created entity");
    check_alive(manager, second, true, "Second created entity");
    check_alive(manager, 2, false, "ID equal to the slot count");
    check_alive(manager, std::numeric_limits<ecs::Entity>::max(), false,
                "Large unknown ID");

    check_destroy(manager, first, "Destroy first entity");
    check_alive(manager, second, true, "Second entity survives destruction of first");
    check_destroy(manager, first, "Destroy first entity again");
    check_destroy(manager, 2, "Destroy ID equal to the slot count");
    check_destroy(manager, std::numeric_limits<ecs::Entity>::max(),
                  "Destroy large unknown ID");
    check_alive(manager, second, true, "Second entity survives invalid destroys");

    const auto third = manager.create();
    if (third == first || third == second) {
        std::cerr << "Day 1 creation must not reuse an issued ID\n";
        ++failures;
    }
    check_alive(manager, third, true, "Entity created after destruction");
    check_alive(manager, first, false, "Destroyed entity stays dead after creation");
    check_destroy(manager, second, "Destroy second entity");
    check_destroy(manager, third, "Destroy third entity");

    return failures == 0 ? 0 : 1;
}
