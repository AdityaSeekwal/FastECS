#pragma once
#include <ecs/entity.hpp>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace ecs{
    struct EntityHash{
        std::size_t operator()(Entity entity) const{
            std::uint64_t hash_integer = static_cast<std::uint64_t>(entity.generation);
            hash_integer <<= 32;
            hash_integer |= entity.index;
            std::hash<std::uint64_t> hasher;
            return hasher(hash_integer);
        }
    };
}