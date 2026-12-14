#include <ecs/entity_manager.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

int main() {
    constexpr std::array<std::size_t, 3> sizes{1'000, 10'000, 100'000};

    for (const std::size_t count : sizes) {
        ecs::EntityManager manager;
        std::vector<ecs::Entity> handles;
        handles.reserve(count);

        // The next step is to time only this loop.
        for (std::size_t i = 0; i < count; ++i) {
            handles.push_back(manager.create());
        }

        // Use the created handles so the workload has an observable result.
        std::uint64_t checksum = 0;
        for (const ecs::Entity entity : handles) {
            checksum += static_cast<std::uint64_t>(entity.index) + entity.generation;
        }
        std::cout << "Untimed creation: " << count << " entities, checksum "
                  << checksum << '\n';
    }
}
