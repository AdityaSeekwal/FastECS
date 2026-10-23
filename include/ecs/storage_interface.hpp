#pragma once
#include <ecs/entity.hpp>

namespace ecs{
    class IStorage{
        public:
            virtual ~IStorage() = default;
            virtual void remove(Entity entity) = 0;
    };
}
