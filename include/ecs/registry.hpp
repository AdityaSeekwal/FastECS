#pragma once
#include <ecs/entity.hpp>
#include <ecs/entity_manager.hpp>
#include <ecs/sparse_set.hpp>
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
            const SparseSet<T>* find_storage() const{
                // typeid ignores top-level cv/ref; keep one concrete storage type per key.
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non-reference component type");

                const auto key = std::type_index{typeid(T)};
                const auto it = storages_.find(key);
                if(it == storages_.end()){
                    return nullptr;
                }

                return static_cast<const SparseSet<T>*>(it->second.get());
            }
            template<typename T>
            SparseSet<T>* find_storage(){
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non-reference component type");
                const auto key = std::type_index(typeid(T));
                const auto it = storages_.find(key);
                if(it == storages_.end()){
                    return nullptr;
                }
                return static_cast<SparseSet<T>*>(it->second.get());
            }
            template<typename T>
            SparseSet<T>& ensure_storage(){
                static_assert(
                    std::is_same_v<T, std::remove_cvref_t<T>>,
                    "Use an unqualified, non reference component type");
                auto existing = find_storage<T>();
                if(existing != nullptr){
                    return *existing;
                }
                auto candidate = std::make_unique<SparseSet<T>>();
                auto key = std::type_index{typeid(T)};
                auto result = storages_.emplace(key, std::move(candidate));
                return *static_cast<SparseSet<T>*>(result.first->second.get());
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
            // Callbacks may edit values; defer entity/component structural changes
            // until iteration has finished.
            template<typename First, typename... Rest, typename Func>
            void each(Func&& callback){
                each_impl<false, First, Rest...>(callback);
                // auto* storage = find_storage<First>();
                // if(storage == nullptr){
                    //     return;
                    // }

                // for(const auto entity : storage->entities()){
                //     const bool matches = (has<Rest>(entity) && ...);
                //     if(matches){
                //         First& component = storage->get(entity);
                //         callback(component, get<Rest>(entity)...);
                //     }
                // }
            }
            // Same mutation rules as each; the full entity handle precedes components.
            template<typename First, typename... Rest, typename Func>
            void each_entity(Func&& callback){
                each_impl<true, First, Rest...>(callback);
                // auto* storage = find_storage<First>();
                // if(storage == nullptr){
                //     return;
                // }

                // for(const auto entity : storage->entities()){
                //     const bool matches = (has<Rest>(entity) && ...);
                //     if(matches){
                //         First& component = storage->get(entity);
                //         callback(entity, component, get<Rest>(entity)...);
                //     }
                // }
            }
        private:
            template<bool WithEntity, typename First, typename... Rest, typename Func>
            void each_impl(Func& callback){
                auto* first = find_storage<First>();
                if(first == nullptr){
                    return;
                }

                auto run = [&](auto*... others){
                    if(((others == nullptr) || ...)){
                        return;
                    }
                    const auto& entities = first->entities();
                    auto& components = first->components();
                    for(std::size_t i = 0; i < entities.size(); ++i){
                        const Entity entity = entities[i];
                        if((others->has(entity) && ...)){
                            if constexpr(WithEntity){
                                callback(entity, components[i], others->get_unchecked(entity)...);
                            }
                            else{
                                callback(components[i], others->get_unchecked(entity)...);
                            }
                        }
                    }
                };
                run(find_storage<Rest>()...);
            }
    };
}
