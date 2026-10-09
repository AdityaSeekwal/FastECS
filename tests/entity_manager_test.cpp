#include <ecs/entity_manager.hpp>

#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace ecs {

// Defined only in the test program. Production clients keep the full index
// range; the named friend lets us arrange otherwise unreachable boundary states.
struct EntityManagerTestAccess {
    static void limit_indices(EntityManager& manager, std::uint32_t maximum) {
        if (!manager.slots_.empty()) {
            throw std::logic_error("Set the test index limit on a fresh manager");
        }
        manager.max_index_ = maximum;
    }

    static Entity set_generation(EntityManager& manager, Entity entity,
                                 std::uint32_t generation) {
        if (!manager.is_alive(entity) || generation == 0) {
            throw std::logic_error("Set a nonzero test generation on a live slot");
        }
        manager.slots_[entity.index].generation = generation;
        return Entity{entity.index, generation};
    }

    static std::size_t slot_count(const EntityManager& manager) {
        return manager.slots_.size();
    }

    static std::size_t free_count(const EntityManager& manager) {
        return manager.free_indices_.size();
    }

    static std::uint32_t generation_at(const EntityManager& manager,
                                       std::uint32_t index) {
        return manager.slots_.at(index).generation;
    }
};

} // namespace ecs

static_assert(ecs::Entity{0, 1} == ecs::Entity{0, 1});
static_assert(ecs::Entity{0, 1} != ecs::Entity{0, 2});
static_assert(ecs::Entity{0, 1} != ecs::Entity{1, 1});

int main() {
    using Access = ecs::EntityManagerTestAccess;
    int failures = 0;

    auto check = [&failures](bool condition, const char* description) {
        if (!condition) {
            std::cerr << description << '\n';
            ++failures;
        }
    };

    // Catch each unexpected exception so all liveness cases get checked.
    auto check_alive = [&failures](const ecs::EntityManager& manager,
                                  ecs::Entity entity, bool expected,
                                  const char* description) {
        try {
            if (manager.is_alive(entity) != expected) {
                std::cerr << description << ": wrong liveness result\n";
                ++failures;
            }
        } catch (const std::exception& error) {
            std::cerr << description << ": unexpected exception: "
                      << error.what() << '\n';
            ++failures;
        }
    };

    auto check_destroy = [&failures, &check_alive](ecs::EntityManager& manager,
                                                  ecs::Entity entity,
                                                  const char* description) {
        try {
            manager.destroy(entity);
        } catch (const std::exception& error) {
            std::cerr << description << ": unexpected exception: "
                      << error.what() << '\n';
            ++failures;
        }
        check_alive(manager, entity, false, description);
    };

    auto check_exhausted = [&check](ecs::EntityManager& manager,
                                    const char* description) {
        const auto slots_before = Access::slot_count(manager);
        const auto free_before = Access::free_count(manager);
        bool overflow_observed = false;
        try {
            (void)manager.create();
        } catch (const std::overflow_error&) {
            overflow_observed = true;
        } catch (const std::exception& error) {
            std::cerr << description << ": unexpected exception: "
                      << error.what() << '\n';
        }
        check(overflow_observed, description);
        check(Access::slot_count(manager) == slots_before &&
              Access::free_count(manager) == free_before,
              "Index exhaustion must leave slot and free-list counts unchanged");
    };

    ecs::EntityManager manager;
    check_alive(manager, {0, 1}, false, "Empty manager, index 0");
    check_destroy(manager, {0, 1}, "Destroy index 0 in an empty manager");

    const auto first = manager.create();
    const auto second = manager.create();
    check(first.index != second.index, "Two live entities need distinct indices");
    check(first.generation == 1 && second.generation == 1,
          "Fresh slots must start at generation 1");

    check_alive(manager, first, true, "First created entity");
    check_alive(manager, second, true, "Second created entity");
    check_alive(manager, {2, 1}, false, "Index equal to the slot count");
    const ecs::Entity unknown{std::numeric_limits<std::uint32_t>::max(), 1};
    check_alive(manager, unknown, false, "Large unknown index");
    check_alive(manager, {first.index, 0}, false, "Generation 0 is invalid");

    check_destroy(manager, first, "Destroy first entity");
    check_alive(manager, second, true, "Second entity survives destruction of first");
    check_destroy(manager, first, "Destroy first entity again");
    check_destroy(manager, {2, 1}, "Destroy index equal to the slot count");
    check_destroy(manager, unknown, "Destroy large unknown index");
    check_alive(manager, second, true, "Second entity survives invalid destroys");

    const auto third = manager.create();
    check(third.index == first.index, "Creation should reuse the available slot");
    check(third.generation == first.generation + 1,
          "Reused slot must have the advanced generation");
    check(third != first, "Same index with a new generation is a different handle");
    check_alive(manager, third, true, "Entity created by recycling");
    check_alive(manager, first, false, "Old handle stays dead after recycling");

    check_destroy(manager, first, "Destroy stale handle after slot reuse");
    check_alive(manager, third, true, "Reused entity survives stale destruction");
    const ecs::Entity future{third.index, third.generation + 1};
    check_alive(manager, future, false, "Future generation is invalid");
    check_destroy(manager, future, "Destroy fabricated future handle");
    check_destroy(manager, {third.index, 0}, "Destroy generation-0 handle");
    check_alive(manager, third, true, "Reused entity survives invalid generations");

    const auto fourth = manager.create();
    check(fourth.index != third.index && fourth.index != second.index,
          "Repeated/stale destruction must not duplicate a free-list entry");
    check(fourth.generation == 1, "New slot after reuse starts at generation 1");
    check_alive(manager, third, true, "Reused entity survives another creation");
    check_alive(manager, fourth, true, "Entity in the next fresh slot");

    check_destroy(manager, second, "Destroy second entity");
    check_destroy(manager, third, "Destroy third entity");
    check_destroy(manager, fourth, "Destroy fourth entity");

    // The largest permitted index is inclusive: limit 1 allows indices 0 and 1.
    ecs::EntityManager limited;
    Access::limit_indices(limited, 1);
    const auto limited_first = limited.create();
    const auto limited_last = limited.create();
    check(limited_first.index == 0 && limited_last.index == 1,
          "Creation must allow the last permitted index");
    check_exhausted(limited, "Fresh creation beyond the index limit must throw");
    check_alive(limited, limited_first, true, "First entity survives index exhaustion");
    check_alive(limited, limited_last, true, "Last entity survives index exhaustion");
    check_destroy(limited, limited_first, "Free a slot at the index limit");
    const auto limited_reused = limited.create();
    check(limited_reused.index == limited_first.index &&
          limited_reused.generation == limited_first.generation + 1,
          "Reuse must work even when fresh index space is exhausted");
    check_alive(limited, limited_first, false, "Old limited handle stays stale");
    check_alive(limited, limited_reused, true, "Reused limited entity is alive");
    check_exhausted(limited, "Creation must throw again when no free slot remains");

    // Move one real slot close to UINT32_MAX, then exercise actual destroy/create
    // logic at the final two generations without billions of recycle operations.
    ecs::EntityManager retiring;
    Access::limit_indices(retiring, 1);
    const auto initial = retiring.create();
    const auto maximum_generation = std::numeric_limits<std::uint32_t>::max();
    const auto penultimate = Access::set_generation(retiring, initial,
                                                    maximum_generation - 1);
    check_alive(retiring, penultimate, true, "Penultimate generation is alive");
    check_destroy(retiring, penultimate, "Destroy penultimate generation");
    const auto final_handle = retiring.create();
    check(final_handle.index == penultimate.index &&
          final_handle.generation == maximum_generation,
          "A slot may be reused at the maximum generation");
    check_alive(retiring, final_handle, true, "Maximum generation is alive");
    check_destroy(retiring, penultimate, "Stale destroy at the generation boundary");
    check_alive(retiring, final_handle, true, "Maximum handle survives stale destroy");
    check_destroy(retiring, final_handle, "Destroy maximum generation and retire slot");
    check(Access::generation_at(retiring, final_handle.index) == maximum_generation,
          "Retired generation must remain at the maximum instead of wrapping");
    check(Access::free_count(retiring) == 0 && Access::slot_count(retiring) == 1,
          "Retired slot must stay in slot storage and out of the free list");
    check_destroy(retiring, final_handle, "Destroy retired handle again");
    check_alive(retiring, {final_handle.index, 0}, false, "Retired slot rejects generation 0");
    check_alive(retiring, initial, false, "Retired slot cannot revive its original handle");
    const auto replacement = retiring.create();
    check(replacement.index == 1 && replacement.generation == 1,
          "Creation must use a fresh slot instead of the retired index");
    check_alive(retiring, replacement, true, "Replacement for retired slot is alive");
    check_exhausted(retiring, "A retired slot cannot satisfy exhausted fresh creation");

    return failures == 0 ? 0 : 1;
}
