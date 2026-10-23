#pragma once
#include <ecs/entity.hpp>
#include <ecs/entity_manager.hpp>
#include <ecs/component_storage.hpp>
#include <ecs/storage_interface.hpp>
#include <memory>
#include <typeindex>
#include <unordered_map>
#include <stdexcept>
#include <utility>
#include <type_traits>

namespace ecs{
    class Registry{
        private:
            EntityManager entities_;
            std::unordered_map<std::type_index, std::unique_ptr<IStorage>> storages_;
            friend struct RegistryTestAccess;
            template<typename T>
            const ComponentStorage<T>* find_storage() const{
                // typeid ignores top-level cv/ref; keep one concrete storage type per key.
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non-reference component type");

                const auto key = std::type_index{typeid(T)};
                const auto it = storages_.find(key);
                if(it == storages_.end()){
                    return nullptr;
                }

                return static_cast<const ComponentStorage<T>*>(it->second.get());
            }
            template<typename T>
            ComponentStorage<T>* find_storage(){
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non-reference component type");
                const auto key = std::type_index(typeid(T));
                const auto it = storages_.find(key);
                if(it == storages_.end()){
                    return nullptr;
                }
                return static_cast<ComponentStorage<T>*>(it->second.get());
            }
            template<typename T>
            ComponentStorage<T>& ensure_storage(){
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non reference component type");
                auto existing = find_storage<T>();
                if(existing != nullptr){
                    return *existing;
                }
                auto candidate = std::make_unique<ComponentStorage<T>>();
                auto key = std::type_index{typeid(T)};
                auto result = storages_.emplace(key, std::move(candidate));
                return *static_cast<ComponentStorage<T>*>(result.first->second.get());
            }
        public:
            Entity create();
            void destroy(Entity entity);
            template<typename T>
            void add(Entity entity,T component){
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non reference component type");
                if(!entities_.is_alive(entity)){
                    throw std::invalid_argument("Cannot add component: entity handle is invalid or no longer alive");
                }
                ensure_storage<T>().add(entity, std::move(component));
            }
            template<typename T>
            bool has(Entity entity) const{
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non reference component type");
                if(!entities_.is_alive(entity)){
                    return false;
                }
                const auto* storage = find_storage<T>();
                return storage != nullptr && storage->has(entity);
            }
            template<typename T>
            T& get(Entity entity){
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non reference component type");
                if(!entities_.is_alive(entity)){
                    throw std::out_of_range("Cannot get component: entity handle is invalid or no longer alive");
                }
                auto* storage = find_storage<T>();
                if (storage == nullptr){
                    throw std::out_of_range("Component storage is not registered");
                }
                return storage->get(entity);
            }
            template<typename T>
            void remove(Entity entity){
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non reference component type");
                if(!entities_.is_alive(entity)){
                    return;
                }
                auto* storage = find_storage<T>();
                if (storage == nullptr) {
                    return;
                }
                storage->remove(entity);
            }
    };
}
