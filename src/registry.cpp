#include <ecs/registry.hpp>
#include <ecs/entity.hpp>

namespace ecs{
    Entity Registry::create(){
        return entities_.create();
    }
    void Registry::destroy(Entity entity){
        if(!entities_.is_alive(entity)){
            return;
        }
        for(auto& entry : storages_){
            entry.second->remove(entity);
        }
        entities_.destroy(entity);
    }
}