#pragma once
#include <ecs/entity.hpp>
#include <ecs/entity_manager.hpp>
#include <ecs/components.hpp>
#include <ecs/component_storage.hpp>
#include <stdexcept>
#include <utility>
#include <type_traits>

namespace ecs{
    class Registry{
        private:
            EntityManager entities_;
            ComponentStorage<ecs::Position> positions_;
            ComponentStorage<ecs::Velocity> velocities_;
        public:
            Entity create();
            void destroy(Entity entity);
            template<typename T>
            void add(Entity entity,T component){
                static_assert(
                    std::is_same_v<T, Position> || std::is_same_v<T, Velocity>,
                    "Registry supports only Position and Velocity");
                if(!entities_.is_alive(entity)){
                    throw std::invalid_argument("Cannot add component: entity handle is invalid or no longer alive");
                }
                if constexpr (std::is_same_v<T, Position>){
                    positions_.add(entity, std::move(component));
                }
                else {
                    velocities_.add(entity, std::move(component));
                }
            }
            template<typename T>
            bool has(Entity entity) const{
                static_assert(
                    std::is_same_v<T, Position> || std::is_same_v<T,Velocity>,
                    "Registry supports only Position and Velocity");
                if(!entities_.is_alive(entity)){
                    return false;
                }
                if constexpr (std::is_same_v<T, Position>){
                    return positions_.has(entity);
                }
                else{
                    return velocities_.has(entity);
                }
            }
            template<typename T>
            T& get(Entity entity){
                static_assert(
                    std::is_same_v<T, Position> || std::is_same_v<T,Velocity>,
                    "Registry supports only Position and Velocity");
                if(!entities_.is_alive(entity)){
                    throw std::out_of_range("Cannot get component: entity handle is invalid or no longer alive");
                }
                if constexpr (std::is_same_v<T, Position>){
                    return positions_.get(entity);
                }
                else{
                    return velocities_.get(entity);
                }
            }
            template<typename T>
            void remove(Entity entity){
                static_assert(
                    std::is_same_v<T, Position> || std::is_same_v<T,Velocity>,
                    "Registry supports only Position and Velocity");
                if(!entities_.is_alive(entity)){
                    return;
                }
                if constexpr (std::is_same_v<T, Position>){
                    positions_.remove(entity);
                }
                else{
                    velocities_.remove(entity);
                }
            }
    };
}