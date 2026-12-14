#pragma once
#include <ecs/storage_interface.hpp>
#include <ecs/entity.hpp>
#include <cstddef>
#include <limits>
#include <vector>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace ecs{
    template <typename T>
    class SparseSet : public IStorage{
        static_assert(
            std::is_nothrow_move_constructible_v<T>,
            "SparseSet requires nothrow move construction"
        );
        static_assert(
            std::is_nothrow_move_assignable_v<T>,
            "SparseSet requires nothrow move assignment"
        );
        private:
            static constexpr std::size_t invalid_dense_index = std::numeric_limits<std::size_t>::max();
            std::vector<Entity> dense_entities_;
            std::vector<T> dense_components_;
            std::vector<std::size_t> sparse_;
            friend struct SparseSetTestAccess;
        public:
            bool has(Entity entity) const{
                if(entity.index >= sparse_.size()){
                    return false;
                }
                const auto dense_position = sparse_[entity.index];
                if(dense_position == invalid_dense_index || dense_position >= dense_entities_.size()){
                    return false;
                }
                return dense_entities_[dense_position] == entity;
            };
            T& get(Entity entity){
                if(!has(entity)){
                    throw std::out_of_range("Cannot get component: entity does not have this component");
                }
                return dense_components_[sparse_[entity.index]];
            }
            void add(Entity entity, T component){
                emplace(entity, std::move(component));
            }
            template<typename... Args>
            T& emplace(Entity entity, Args&&... args){
                const auto index = static_cast<std::size_t>(entity.index);
                if(index < sparse_.size() && sparse_[index] != invalid_dense_index){
                    throw std::logic_error("Cannot insert component: entity index already has this component type");
                }
                if(index >= sparse_.max_size()){
                    throw std::length_error("Cannot insert component: entity index exceeds sparse storage capacity");
                }
                if(index >= sparse_.size()){
                    sparse_.resize(index + 1, invalid_dense_index);
                }

                const auto dense_position = dense_entities_.size();
                dense_entities_.push_back(entity);
                try{
                    dense_components_.emplace_back(
                        std::forward<Args>(args)...
                    );
                }catch(...){
                    dense_entities_.pop_back();
                    throw;
                }

                // Expose the mapping only after both dense appends succeed.
                sparse_[index] = dense_position;
                return dense_components_.back();
            }
            void remove(Entity entity) override {
                if (!has(entity)) {
                    return;
                }

                const auto dense_position = sparse_[entity.index];
                const auto last_position = dense_entities_.size() - 1;
                if (dense_position != last_position) {
                    const auto moved_entity = dense_entities_.back();
                    dense_components_[dense_position] = std::move(dense_components_.back());
                    dense_entities_[dense_position] = moved_entity;
                    sparse_[moved_entity.index] = dense_position;
                }

                dense_components_.pop_back();
                dense_entities_.pop_back();
                sparse_[entity.index] = invalid_dense_index;
            }
            const std::vector<Entity>& entities() const{
                return dense_entities_;
            }
            std::vector<T>& components() noexcept{
                return dense_components_;
            };
            // Precondition has(entity)
            T& get_unchecked(Entity entity) noexcept{
                return dense_components_[sparse_[entity.index]];
            };
    };
}
