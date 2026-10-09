#include <ecs/entity_manager.hpp>
#include <limits>
#include <stdexcept>

namespace ecs {
    Entity EntityManager::create() {
        if(!free_indices_.empty()){
            const auto index = free_indices_.back();
            free_indices_.pop_back();
            slots_[index].alive = true;
            return Entity{index, slots_[index].generation};
        }
        auto sz = slots_.size();
        if(sz > max_index_){
            throw std::overflow_error("Entity Id space exhausted");
        }
        const auto index = static_cast<std::uint32_t>(sz);
        slots_.push_back(Slot{1,true});
        return Entity{index, 1};
    }
    bool EntityManager::is_alive(Entity entity) const {
        auto sz = slots_.size();
        if(entity.index >= sz){
            return false;
        }
        const auto& slot = slots_[entity.index];
        return slot.alive and slot.generation == entity.generation;
    }
    void EntityManager::destroy(Entity entity) {
        if (!is_alive(entity)){
            return;
        }
        auto& slot = slots_[entity.index];
        slot.alive = false;
        if(slot.generation == std::numeric_limits<std::uint32_t>::max()){
            return;
        }
        slot.generation += 1;
        try{
            free_indices_.push_back(entity.index);
        }
        catch(...){
            slot.generation = entity.generation;
            slot.alive = true;
            throw;
        }
    }
}
