#pragma once
#include <ecs/entity.hpp>
#include <ecs/components.hpp>
#include <ecs/entity_hash.hpp>
#include <unordered_map>

namespace ecs{
    class ComponentStorage{
        private:
            std::unordered_map<Entity, Position, EntityHash> components_;
        public:
            void add(Entity entity, Position component);
            Position& get(Entity entity);
            bool has(Entity entity) const;
            void remove(Entity entity);
    };
};
