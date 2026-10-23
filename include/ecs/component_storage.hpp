#pragma once
#include <ecs/entity.hpp>
#include <ecs/entity_hash.hpp>
#include <unordered_map>
#include <stdexcept>
#include <utility>
#include <ecs/storage_interface.hpp>

namespace ecs{
    template<typename T>
    class ComponentStorage : public IStorage{
        private:
            std::unordered_map<Entity, T, EntityHash> components_;
        public:
            void add(Entity entity, T component){
                auto result = components_.emplace(entity, std::move(component));
                if(!result.second){
                    throw std::logic_error("Cannot add component: entity already has this component type");
                }
            }
            T& get(Entity entity){
                return components_.at(entity);
            }
            bool has(Entity entity) const{
                return components_.contains(entity);
            }
            void remove(Entity entity) override{
                components_.erase(entity);
            }
            template<typename... Args>
            T& emplace(Entity entity, Args&& ... args){
                auto result = components_.try_emplace(entity, std::forward<Args>(args)...);
                if(!result.second){
                    throw std::logic_error("Cannot emplace component: entity already has this component type");
                }
                return result.first->second;
            }
    };
};
