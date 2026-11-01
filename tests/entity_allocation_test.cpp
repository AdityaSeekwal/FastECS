#include <ecs/entity_manager.hpp>
#include <ecs/registry.hpp>
#include <ecs/components.hpp>
#include <ecs/sparse_set.hpp>

#include "sparse_set_test_access.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <initializer_list>
#include <limits>
#include <new>
#include <stdexcept>

namespace {
bool fail_next_allocation = false;
int allocations_before_failure = -1;
struct RegistrationComponent { int value; };
}

// This replacement affects only this test executable, never the core library's
// other clients. The test is single-threaded and uses normally aligned types.
void* operator new(std::size_t size) {
    if (fail_next_allocation) {
        fail_next_allocation = false;
        throw std::bad_alloc{};
    }
    if (allocations_before_failure >= 0) {
        if (allocations_before_failure == 0) {
            allocations_before_failure = -1;
            throw std::bad_alloc{};
        }
        --allocations_before_failure;
    }
    if (void* memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc{};
}

void operator delete(void* memory) noexcept {
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}

int main() {
    ecs::EntityManager manager;
    const auto original = manager.create();

    // First destruction grows the initially empty free list. Fail exactly that
    // allocation, after the slot has been marked dead and its generation changed.
    bool allocation_error_observed = false;
    fail_next_allocation = true;
    try {
        manager.destroy(original);
    } catch (const std::bad_alloc&) {
        allocation_error_observed = true;
    } catch (...) {
        fail_next_allocation = false;
        std::cerr << "Destruction propagated an unexpected exception type\n";
        return 1;
    }
    fail_next_allocation = false;

    if (!allocation_error_observed) {
        std::cerr << "Expected the free-list allocation to fail and propagate\n";
        return 1;
    }
    if (!manager.is_alive(original)) {
        std::cerr << "Failed destruction must restore the original alive handle\n";
        return 1;
    }

    manager.destroy(original);
    if (manager.is_alive(original)) {
        std::cerr << "Retrying destruction must invalidate the original handle\n";
        return 1;
    }
    const auto reused = manager.create();
    if (reused.index != original.index ||
        reused.generation != original.generation + 1 ||
        !manager.is_alive(reused) || manager.is_alive(original)) {
        std::cerr << "Retry and reuse must advance the generation exactly once\n";
        return 1;
    }

    manager.destroy(original);
    const auto another = manager.create();
    if (!manager.is_alive(reused) || !manager.is_alive(another) ||
        another.index == reused.index) {
        std::cerr << "Rollback and retry must not leave duplicate free indices\n";
        return 1;
    }
    // A failed registry destroy restores entity liveness but not components.
    // Lookup alone on a dead handle would mask leaked entries, so force the
    // manager rollback and then inspect and repopulate that same live handle.
    try {
        ecs::Registry registry;
        const auto entity = registry.create();
        const auto unaffected = registry.create();
        registry.add<ecs::Position>(entity, {10.0f, 20.0f});
        registry.add<ecs::Velocity>(entity, {2.0f, 3.0f});
        registry.add<ecs::Position>(unaffected, {30.0f, 40.0f});

        bool registry_failure_observed = false;
        fail_next_allocation = true;
        try {
            registry.destroy(entity);
        } catch (const std::bad_alloc&) {
            registry_failure_observed = true;
        }
        fail_next_allocation = false;
        if (!registry_failure_observed || registry.has<ecs::Position>(entity) ||
            registry.has<ecs::Velocity>(entity)) {
            std::cerr << "Failed registry destroy must propagate after removing both components\n";
            return 1;
        }
        bool position_missing = false;
        try {
            (void)registry.get<ecs::Position>(entity);
        } catch (const std::out_of_range&) {
            position_missing = true;
        }
        bool velocity_missing = false;
        try {
            (void)registry.get<ecs::Velocity>(entity);
        } catch (const std::out_of_range&) {
            velocity_missing = true;
        }
        if (!position_missing || !velocity_missing ||
            registry.get<ecs::Position>(unaffected).x != 30.0f ||
            registry.get<ecs::Position>(unaffected).y != 40.0f) {
            std::cerr << "Failed registry destroy must preserve other entities and report missing components\n";
            return 1;
        }

        // Successful adds prove the same generation is alive and its entries
        // really were erased, rather than merely hidden by a liveness check.
        registry.add<ecs::Position>(entity, {50.0f, 60.0f});
        registry.add<ecs::Velocity>(entity, {5.0f, 6.0f});
        registry.destroy(entity);
        const auto replacement = registry.create();
        if (replacement.index != entity.index || replacement.generation != entity.generation + 1 ||
            registry.has<ecs::Position>(replacement) || registry.has<ecs::Velocity>(replacement)) {
            std::cerr << "Registry retry must recycle once without inherited components\n";
            return 1;
        }
        registry.add<ecs::Position>(replacement, {70.0f, 80.0f});
        registry.destroy(entity);
        if (registry.get<ecs::Position>(replacement).x != 70.0f) {
            std::cerr << "Stale destroy after registry rollback/retry must preserve the replacement\n";
            return 1;
        }
    } catch (const std::exception& error) {
        fail_next_allocation = false;
        std::cerr << "Unexpected registry allocation-test exception: " << error.what() << '\n';
        return 1;
    }
    // Fail successive allocations through registration and sparse insertion,
    // stopping when the whole operation succeeds. Retry may reuse empty storage.
    bool registration_succeeded = false;
    int registration_failures = 0;
    for (int failure_index = 0; failure_index < 16; ++failure_index) {
        try {
            ecs::Registry registry;
            const auto entity = registry.create();
            bool registration_failure = false;
            allocations_before_failure = failure_index;
            try {
                registry.add<RegistrationComponent>(entity, {10});
            } catch (const std::bad_alloc&) {
                registration_failure = true;
            }
            allocations_before_failure = -1;
            if (registration_failure) {
                ++registration_failures;
                if (registry.has<RegistrationComponent>(entity)) {
                    std::cerr << "Failed first add must propagate and leave the component absent\n";
                    return 1;
                }
                registry.add<RegistrationComponent>(entity, {20});
            } else {
                registration_succeeded = true;
            }
            const int expected_value = registration_failure ? 20 : 10;
            if (registry.get<RegistrationComponent>(entity).value != expected_value) {
                std::cerr << "First add or retry must expose the correct component through its storage\n";
                return 1;
            }
            if (registration_succeeded) {
                break;
            }
        } catch (const std::exception& error) {
            allocations_before_failure = -1;
            std::cerr << "Unexpected registration failure-test exception: " << error.what() << '\n';
            return 1;
        }
    }
    if (!registration_succeeded || registration_failures == 0) {
        std::cerr << "Registration allocation checks must exercise failures and eventual success\n";
        return 1;
    }
    // Fail successive allocations until insertion succeeds. This covers sparse
    // growth, entity growth, and component growth without fixing a growth policy.
    for (const bool populated : {false, true}) {
        bool reached_success = false;
        int failures_seen = 0;
        for (int failure_index = 0; failure_index < 8; ++failure_index) {
            try {
                ecs::SparseSet<ecs::Position> storage;
                const ecs::Entity existing{0, 1};
                const ecs::Entity inserted{64, 3};
                if (populated) {
                    storage.add(existing, {1.0f, 2.0f});
                }

                bool insertion_failed = false;
                allocations_before_failure = failure_index;
                try {
                    storage.add(inserted, {10.0f, 20.0f});
                } catch (const std::bad_alloc&) {
                    insertion_failed = true;
                }
                allocations_before_failure = -1;

                if (!ecs::SparseSetTestAccess::invariants_hold(storage)) {
                    std::cerr << "Sparse insertion must preserve both mapping directions and dense sizes\n";
                    return 1;
                }
                if (populated && (!storage.has(existing) ||
                    storage.get(existing).x != 1.0f || storage.get(existing).y != 2.0f)) {
                    std::cerr << "Sparse insertion failure must preserve existing components\n";
                    return 1;
                }

                if (insertion_failed) {
                    ++failures_seen;
                    if (storage.has(inserted)) {
                        std::cerr << "Failed sparse insertion must leave the new handle absent\n";
                        return 1;
                    }
                    bool missing_error = false;
                    try {
                        storage.get(inserted);
                    } catch (const std::out_of_range&) {
                        missing_error = true;
                    }
                    if (!missing_error) {
                        std::cerr << "Failed sparse insertion must not expose a component\n";
                        return 1;
                    }
                    storage.add(inserted, {30.0f, 40.0f});
                } else {
                    reached_success = true;
                }

                const float expected_x = insertion_failed ? 30.0f : 10.0f;
                const float expected_y = insertion_failed ? 40.0f : 20.0f;
                if (!ecs::SparseSetTestAccess::invariants_hold(storage) ||
                    !storage.has(inserted) || storage.has({64, 2}) ||
                    storage.get(inserted).x != expected_x || storage.get(inserted).y != expected_y) {
                    std::cerr << "Sparse insertion or retry must publish the correct component and handle\n";
                    return 1;
                }
                if (reached_success) {
                    break;
                }
            } catch (const std::exception& error) {
                allocations_before_failure = -1;
                std::cerr << "Unexpected sparse allocation-test exception: " << error.what() << '\n';
                return 1;
            }
        }
        if (!reached_success || failures_seen == 0 || (!populated && failures_seen < 3)) {
            std::cerr << "Sparse allocation checks must exercise each first-insertion allocation and successful retry\n";
            return 1;
        }
    }

    // Intercept allocation before a maximum-index resize can request huge memory.
    try {
        ecs::SparseSet<ecs::Position> storage;
        const ecs::Entity maximum{std::numeric_limits<std::uint32_t>::max(), 1};
        bool growth_failed = false;
        fail_next_allocation = true;
        try {
            storage.add(maximum, {1.0f, 2.0f});
        } catch (const std::bad_alloc&) {
            growth_failed = true;
        } catch (const std::length_error&) {
            growth_failed = true;
        }
        fail_next_allocation = false;
        if (!growth_failed || storage.has(maximum) ||
            !ecs::SparseSetTestAccess::invariants_hold(storage)) {
            std::cerr << "Failed maximum-index insertion must preserve an empty valid sparse set\n";
            return 1;
        }
        storage.add({0, 1}, {3.0f, 4.0f});
        if (!ecs::SparseSetTestAccess::invariants_hold(storage) || storage.get({0, 1}).x != 3.0f) {
            std::cerr << "Sparse storage must remain usable after failed maximum-index growth\n";
            return 1;
        }
    } catch (const std::exception& error) {
        fail_next_allocation = false;
        std::cerr << "Unexpected maximum-index sparse exception: " << error.what() << '\n';
        return 1;
    }
    try {
        ecs::SparseSet<ecs::Position> storage;
        storage.emplace({7, 1}, 1.0f, 2.0f);
        storage.emplace({0, 1}, 3.0f, 4.0f);
        storage.emplace({20, 1}, 5.0f, 6.0f);

        fail_next_allocation = true;
        storage.remove({0, 1});
        const bool no_allocation = fail_next_allocation;
        fail_next_allocation = false;

        if (!no_allocation || storage.has({0, 1}) ||
            !ecs::SparseSetTestAccess::invariants_hold(storage) ||
            storage.get({7, 1}).x != 1.0f || storage.get({20, 1}).x != 5.0f) {
            std::cerr << "Sparse removal must repair mappings without allocating\n";
            return 1;
        }
    } catch (const std::exception& error) {
        fail_next_allocation = false;
        std::cerr << "Unexpected sparse removal exception: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
