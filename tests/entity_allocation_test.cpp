#include <ecs/entity_manager.hpp>

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <new>

namespace {
bool fail_next_allocation = false;
}

// This replacement affects only this test executable, never the core library's
// other clients. The test is single-threaded and uses normally aligned types.
void* operator new(std::size_t size) {
    if (fail_next_allocation) {
        fail_next_allocation = false;
        throw std::bad_alloc{};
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
    return 0;
}
