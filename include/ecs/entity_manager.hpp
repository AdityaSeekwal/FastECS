#pragma once
#include <ecs/entity.hpp>
#include <vector>
#include <cstdint>

namespace ecs {
    class EntityManager {
        private:
            std::vector<std::uint8_t> alive_;
        public:
            Entity create();
            void destroy(Entity entity);
            bool is_alive(Entity entity) const;
    };
}
