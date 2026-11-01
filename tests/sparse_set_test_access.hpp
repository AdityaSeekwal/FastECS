#pragma once

#include <ecs/sparse_set.hpp>

#include <cstddef>

namespace ecs {

// Private test access checks both directions without adding a public debug API.
struct SparseSetTestAccess {
    template<typename T>
    static bool invariants_hold(const SparseSet<T>& storage) {
        if (storage.dense_entities_.size() != storage.dense_components_.size()) {
            return false;
        }

        for (std::size_t position = 0; position < storage.dense_entities_.size(); ++position) {
            const auto entity = storage.dense_entities_[position];
            if (entity.index >= storage.sparse_.size() ||
                storage.sparse_[entity.index] != position) {
                return false;
            }
        }

        for (std::size_t index = 0; index < storage.sparse_.size(); ++index) {
            const auto position = storage.sparse_[index];
            if (position == SparseSet<T>::invalid_dense_index) {
                continue;
            }
            if (position >= storage.dense_entities_.size() ||
                storage.dense_entities_[position].index != index) {
                return false;
            }
        }

        return true;
    }
};

} // namespace ecs
