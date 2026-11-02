#pragma once
#include <cstdint>

namespace ecs{
    struct Position{
        float x{};
        float y{};
    };    
    struct Velocity{
        float x{};
        float y{};
    };
    struct Lifetime{
        float remaining{};
    };
    struct Color{
        std::uint8_t r{}, g{}, b{};
    };
}