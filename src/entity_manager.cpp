#include <ecs/entity_manager.hpp>
#include <limits>
#include <stdexcept>

namespace ecs {
    Entity EntityManager::create() {
        auto sz = alive_.size();
        if(sz > std::numeric_limits<Entity>::max()){
            throw std::overflow_error("Entity Id space exhausted");
        }
        Entity newEntity = static_cast<Entity>(sz);
        alive_.push_back(1);
        return newEntity;
    }
    bool EntityManager::is_alive(Entity entity) const {
        auto sz = alive_.size();
        if(entity >= sz){
            return false;
        }
        return alive_[entity];
    }
    void EntityManager::destroy(Entity entity) {
        auto sz = alive_.size();
        if(entity >= sz) {
            return;
        }
        alive_[entity] = 0;
    }
}
