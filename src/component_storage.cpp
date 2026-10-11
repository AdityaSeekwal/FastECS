#include <ecs/component_storage.hpp>
#include <ecs/entity.hpp>
#include <ecs/components.hpp>
#include <stdexcept>

namespace ecs{
    void ComponentStorage::add(Entity entity, Position component){
        auto result = components_.emplace(entity, component);
        if(!result.second){
            throw std::logic_error("Cannot add Position: entity already has a Position component");
        }
    }
    Position& ComponentStorage::get(Entity entity){
        return components_.at(entity);
    }
    bool ComponentStorage::has(Entity entity) const{
        return components_.contains(entity);
    }
    void ComponentStorage::remove(Entity entity){
        components_.erase(entity);
    }
}
