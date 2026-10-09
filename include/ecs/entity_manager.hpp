#pragma once
#include <ecs/entity.hpp>
#include <vector>
#include <cstdint>
#include <limits>

namespace ecs {
    class EntityManager {
        private:
            struct Slot {
                std::uint32_t generation{1};
                bool alive{false};
            };
            std::uint32_t max_index_ = std::numeric_limits<std::uint32_t>::max();
            std::vector<Slot> slots_;
            std::vector<std::uint32_t> free_indices_;
            friend struct EntityManagerTestAccess;
        public:
            Entity create();
            void destroy(Entity entity);
            bool is_alive(Entity entity) const;
    };
}
