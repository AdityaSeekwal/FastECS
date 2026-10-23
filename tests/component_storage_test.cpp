#include <ecs/component_storage.hpp>
#include <ecs/components.hpp>
#include <ecs/storage_interface.hpp>

#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

// The counter outlives every resource that refers to it.
struct TrackedResource {
    int value;
    int& destructions;

    TrackedResource(int initial_value, int& destruction_count)
        : value{initial_value}, destructions{destruction_count} {}

    ~TrackedResource() { ++destructions; }
};

struct ForwardingInput {
    bool consumed{false};
};

// Distinct constructors make the forwarded argument category observable.
struct ForwardingProbe {
    bool received_rvalue;

    explicit ForwardingProbe(ForwardingInput&) : received_rvalue{false} {}
    explicit ForwardingProbe(ForwardingInput&& input) : received_rvalue{true} {
        input.consumed = true;
    }
};

struct CheckedValue {
    int value;

    explicit CheckedValue(int initial_value) : value{initial_value} {
        if (initial_value < 0) {
            throw std::runtime_error("Negative test value");
        }
    }
};

} // namespace

static_assert(ecs::Position{}.x == 0.0f && ecs::Position{}.y == 0.0f);
static_assert(ecs::Velocity{}.x == 0.0f && ecs::Velocity{}.y == 0.0f);

int main() {
    int failures = 0;
    auto check = [&failures](bool condition, const char* description) {
        if (!condition) {
            std::cerr << description << '\n';
            ++failures;
        }
    };

    try {
        ecs::ComponentStorage<ecs::Position> storage;
        const ecs::ComponentStorage<ecs::Position>& read_only = storage;
        const ecs::Entity first{3, 1};
        const ecs::Entity equal_first{3, 1};
        const ecs::Entity other{4, 1};
        const ecs::Entity next_generation{3, 2};

        auto check_missing = [&storage, &read_only, &check](ecs::Entity entity) {
            check(!read_only.has(entity), "Missing handle must not have a Position");
            bool out_of_range_observed = false;
            try {
                (void)storage.get(entity);
            } catch (const std::out_of_range&) {
                out_of_range_observed = true;
            }
            check(out_of_range_observed, "Missing get must throw std::out_of_range");
            check(!read_only.has(entity), "Failed get must not insert a component");
        };

        check_missing(first);
        storage.remove(first);
        check_missing(first);

        ecs::Position input{10.0f, 20.0f};
        storage.add(first, input);
        input.x = 99.0f;
        check(read_only.has(equal_first), "Equal handles must find the same component");
        check(storage.get(first).x == 10.0f && storage.get(first).y == 20.0f,
              "Storage must own a copy of the added Position");

        ecs::Position& position = storage.get(equal_first);
        position.x = 15.0f;
        check(storage.get(first).x == 15.0f,
              "Updates through a get reference must change the stored value");

        bool duplicate_observed = false;
        try {
            storage.add(equal_first, {50.0f, 60.0f});
        } catch (const std::out_of_range&) {
            check(false, "Duplicate add must report logic_error, not out_of_range");
        } catch (const std::logic_error&) {
            duplicate_observed = true;
        }
        check(duplicate_observed, "Duplicate add must throw std::logic_error");
        check(storage.get(first).x == 15.0f && storage.get(first).y == 20.0f,
              "Duplicate add must preserve the existing component");

        storage.add(other, {30.0f, 40.0f});
        check_missing(next_generation);
        storage.remove(next_generation);
        check(read_only.has(first), "Removing a different generation must preserve the entry");

        // Standalone storage distinguishes full handles; it does not check liveness.
        storage.add(next_generation, {70.0f, 80.0f});
        check(storage.get(first).x == 15.0f && storage.get(next_generation).x == 70.0f,
              "Different generations at one index must have independent values");

        ecs::ComponentStorage<ecs::Velocity> velocities;
        check(!velocities.has(first), "Position membership must not imply Velocity membership");
        velocities.add(first, {2.0f, 3.0f});
        ecs::Velocity& velocity = velocities.get(first);
        velocity.x = 4.0f;
        check(velocities.get(equal_first).x == 4.0f && velocities.get(first).y == 3.0f,
              "Velocity storage must return references to its own values");
        check(storage.get(first).x == 15.0f,
              "Updating Velocity must not change Position for the same handle");

        bool velocity_duplicate_observed = false;
        try {
            velocities.add(first, {50.0f, 60.0f});
        } catch (const std::out_of_range&) {
            check(false, "Duplicate Velocity add must report logic_error, not out_of_range");
        } catch (const std::logic_error&) {
            velocity_duplicate_observed = true;
        }
        check(velocity_duplicate_observed, "Velocity storage must reject duplicates");
        check(velocities.get(first).x == 4.0f && velocities.get(first).y == 3.0f,
              "Duplicate Velocity add must preserve its existing value");

        storage.remove(first);
        check_missing(equal_first);
        check(velocities.has(first), "Removing Position must preserve Velocity for the same handle");
        velocities.remove(first);
        velocities.remove(first);
        check(!velocities.has(first), "Repeated Velocity removal must leave it absent");
        bool missing_velocity_observed = false;
        try {
            (void)velocities.get(first);
        } catch (const std::out_of_range&) {
            missing_velocity_observed = true;
        }
        check(missing_velocity_observed && !velocities.has(first),
              "Missing Velocity get must throw without inserting");
        storage.remove(first);
        check(storage.get(other).x == 30.0f && storage.get(other).y == 40.0f,
              "Removal must preserve another entity's component");
        check(storage.get(next_generation).x == 70.0f,
              "Repeated removal of an older handle must preserve the newer handle");

        storage.add(first, {1.0f, 2.0f});
        check(storage.get(first).x == 1.0f && storage.get(first).y == 2.0f,
              "An explicitly removed handle can be added again");

        const auto maximum = std::numeric_limits<std::uint32_t>::max();
        const ecs::Entity boundary{maximum, maximum};
        storage.add(boundary, {90.0f, 100.0f});
        check(read_only.has(boundary) && storage.get(boundary).y == 100.0f,
              "Maximum index and generation must work as a map key");
        storage.remove(boundary);
        check_missing(boundary);

        int resource_destructions = 0;
        {
            ecs::ComponentStorage<std::unique_ptr<TrackedResource>> resources;
            auto owner = std::make_unique<TrackedResource>(42, resource_destructions);
            const auto* original_resource = owner.get(); // Non-owning observation.
            resources.add(first, std::move(owner));
            check(!owner, "Moving a unique_ptr into storage must empty the original owner");
            check(resources.get(first).get() == original_resource &&
                  resources.get(first)->value == 42,
                  "Storage must own the original resource without copying it");
            check(resource_destructions == 0, "Ownership transfer must not destroy the resource");

            bool resource_duplicate_observed = false;
            try {
                resources.add(first, std::make_unique<TrackedResource>(99, resource_destructions));
            } catch (const std::out_of_range&) {
                check(false, "Duplicate resource add must report logic_error, not out_of_range");
            } catch (const std::logic_error&) {
                resource_duplicate_observed = true;
            }
            check(resource_duplicate_observed && resources.get(first)->value == 42,
                  "Duplicate resource add must preserve the stored resource");
            check(resource_destructions == 1, "Rejected add must release its incoming resource");

            resources.remove(first);
            check(!resources.has(first) && resource_destructions == 2,
                  "Removing the component must release its resource exactly once");
            resources.remove(first);
            check(resource_destructions == 2, "Repeated removal must not release it again");
            resources.add(other, std::make_unique<TrackedResource>(7, resource_destructions));
        }
        check(resource_destructions == 3,
              "Destroying storage must release the remaining resource exactly once");

        ecs::ComponentStorage<ecs::Position> inplace_positions;
        auto& inserted_position = inplace_positions.emplace(first, 1.0f, 2.0f);
        check(inserted_position.x == 1.0f && inserted_position.y == 2.0f,
              "emplace must construct Position from its field arguments");
        check(&inserted_position == &inplace_positions.get(first),
              "emplace must return a reference to the stored component");
        inserted_position.x = 5.0f;
        check(inplace_positions.get(first).x == 5.0f,
              "Changing the emplace result must update storage");

        ecs::ComponentStorage<std::string> labels;
        check(labels.emplace(first, 4, 'x') == "xxxx",
              "emplace must forward multiple string constructor arguments");
        check(labels.emplace(other).empty(), "emplace must support zero constructor arguments");

        ecs::ComponentStorage<ForwardingProbe> forwarding;
        ForwardingInput lvalue_input;
        check(!forwarding.emplace(first, lvalue_input).received_rvalue && !lvalue_input.consumed,
              "Forwarding an lvalue must select the lvalue constructor");
        ForwardingInput rvalue_input;
        check(forwarding.emplace(other, std::move(rvalue_input)).received_rvalue && rvalue_input.consumed,
              "Forwarding an rvalue must select the rvalue constructor");

        int inplace_destructions = 0;
        {
            ecs::ComponentStorage<std::unique_ptr<TrackedResource>> resources;
            auto owner = std::make_unique<TrackedResource>(42, inplace_destructions);
            auto& stored_owner = resources.emplace(first, std::move(owner));
            check(!owner && stored_owner->value == 42 && inplace_destructions == 0,
                  "emplace must transfer a move-only argument into its component");
            auto candidate = std::make_unique<TrackedResource>(99, inplace_destructions);
            bool duplicate_emplace_observed = false;
            try {
                (void)resources.emplace(first, std::move(candidate));
            } catch (const std::out_of_range&) {
                check(false, "Duplicate emplace must report logic_error, not out_of_range");
            } catch (const std::logic_error&) {
                duplicate_emplace_observed = true;
            }
            check(duplicate_emplace_observed && stored_owner->value == 42,
                  "Duplicate emplace must reject replacement of the stored component");
            check(candidate && candidate->value == 99 && inplace_destructions == 0,
                  "Duplicate try_emplace must not consume the forwarded unique_ptr");
        }
        check(inplace_destructions == 2, "Both unique_ptr resources must be released exactly once");

        ecs::ComponentStorage<CheckedValue> checked_values;
        checked_values.emplace(first, 10);
        bool constructor_failure_observed = false;
        try {
            (void)checked_values.emplace(other, -1);
        } catch (const std::runtime_error&) {
            constructor_failure_observed = true;
        }
        check(constructor_failure_observed && !checked_values.has(other) &&
              checked_values.get(first).value == 10,
              "Failed construction must leave the new key absent and existing values intact");
        check(checked_values.emplace(other, 20).value == 20,
              "emplace must allow retry after a constructor exception");
        bool duplicate_before_construction = false;
        try {
            (void)checked_values.emplace(first, -1);
        } catch (const std::out_of_range&) {
            check(false, "Duplicate construction must report logic_error, not out_of_range");
        } catch (const std::logic_error&) {
            duplicate_before_construction = true;
        }
        check(duplicate_before_construction && checked_values.get(first).value == 10,
              "Duplicate emplace must not invoke the component constructor");

        ecs::ComponentStorage<ecs::Position> interface_positions;
        interface_positions.add(first, {10.0f, 20.0f});
        interface_positions.add(other, {30.0f, 40.0f});
        ecs::IStorage& position_interface = interface_positions;
        position_interface.remove(first);
        position_interface.remove(first);
        check(!interface_positions.has(first) && interface_positions.get(other).x == 30.0f,
              "Interface removal must dispatch to Position storage and preserve other entries");

        ecs::ComponentStorage<ecs::Velocity> interface_velocities;
        interface_velocities.add(first, {2.0f, 3.0f});
        ecs::IStorage& velocity_interface = interface_velocities;
        velocity_interface.remove(first);
        check(!interface_velocities.has(first),
              "The same interface must dispatch to Velocity storage");

        int interface_destructions = 0;
        {
            auto concrete = std::make_unique<ecs::ComponentStorage<std::unique_ptr<TrackedResource>>>();
            concrete->emplace(first, std::make_unique<TrackedResource>(42, interface_destructions));
            concrete->emplace(other, std::make_unique<TrackedResource>(7, interface_destructions));
            auto* view = concrete.get(); // Non-owning; the base owner below keeps it alive.
            std::unique_ptr<ecs::IStorage> owner = std::move(concrete);
            owner->remove(first);
            owner->remove(first);
            check(!view->has(first) && view->get(other)->value == 7 && interface_destructions == 1,
                  "Removal through an owning base pointer must release one resource exactly once");
        }
        check(interface_destructions == 2,
              "Base-pointer destruction must destroy the concrete storage and its remaining resource");
    } catch (const std::exception& error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }

    return failures == 0 ? 0 : 1;
}
