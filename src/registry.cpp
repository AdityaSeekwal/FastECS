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
        positions_.remove(entity);
        velocities_.remove(entity);
        entities_.destroy(entity);
    }
}