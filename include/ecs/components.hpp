#pragma once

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
}