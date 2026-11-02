#pragma once
#include <ecs/registry.hpp>

namespace ecs {
    class MovementSystem {
        public:
            void update(Registry& registry, float dt);
    };

    class GravitySystem {
        public:
            explicit GravitySystem(float acceleration_y);
            void update(Registry& registry, float dt);

        private:
            float acceleration_y_;
    };

    class BoundarySystem {
        public:
            BoundarySystem(float min_x, float max_x, float min_y, float max_y);

            void update(Registry& registry);

        private:
            float min_x_;
            float max_x_;
            float min_y_;
            float max_y_;
    };

    class LifetimeSystem {
        public:
            void update(Registry& registry, float dt);
    };
}
