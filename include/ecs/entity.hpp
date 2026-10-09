#pragma once
#include <cstdint>

namespace ecs {
    struct Entity {
        std::uint32_t index;
        std::uint32_t generation;
        bool operator==(const Entity& other) const = default;
    };
}
