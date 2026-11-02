#include <ecs/systems.hpp>
#include <ecs/components.hpp>

#include <cmath>
#include <stdexcept>
#include <vector>

namespace ecs {
    void MovementSystem::update(Registry& registry, float dt) {
        registry.each<Position, Velocity>(
            [dt](Position& position, const Velocity& velocity) {
                position.x += velocity.x * dt;
                position.y += velocity.y * dt;
            }
        );
    }

    GravitySystem::GravitySystem(float acceleration_y)
        : acceleration_y_{acceleration_y} {}

    void GravitySystem::update(Registry& registry, float dt) {
        registry.each<Velocity>(
            [dt, acceleration_y = acceleration_y_](Velocity& velocity) {
                velocity.y += acceleration_y * dt;
            }
        );
    }

    BoundarySystem::BoundarySystem(float min_x, float max_x, float min_y, float max_y)
        : min_x_{min_x}, max_x_{max_x}, min_y_{min_y}, max_y_{max_y} {
        if (!std::isfinite(min_x_) || !std::isfinite(max_x_) ||
            !std::isfinite(min_y_) || !std::isfinite(max_y_) ||
            min_x_ >= max_x_ || min_y_ >= max_y_) {
            throw std::invalid_argument(
                "BoundarySystem requires finite bounds with min_x < max_x and min_y < max_y"
            );
        }
    }

    void BoundarySystem::update(Registry& registry) {
        registry.each<Position, Velocity>(
            [this](Position& position, Velocity& velocity) {
                if (position.x < min_x_) {
                    position.x = min_x_;
                    velocity.x = std::abs(velocity.x);
                } else if (position.x > max_x_) {
                    position.x = max_x_;
                    velocity.x = -std::abs(velocity.x);
                }

                if (position.y < min_y_) {
                    position.y = min_y_;
                    velocity.y = std::abs(velocity.y);
                } else if (position.y > max_y_) {
                    position.y = max_y_;
                    velocity.y = -std::abs(velocity.y);
                }
            }
        );
    }

    void LifetimeSystem::update(Registry& registry, float dt) {
        std::vector<Entity> expired_entities;
        registry.each_entity<Lifetime>(
            [dt, &expired_entities](Entity entity, Lifetime& lifetime) {
                lifetime.remaining -= dt;
                if (lifetime.remaining <= 0.0f) {
                    expired_entities.push_back(entity);
                }
            }
        );
        // Destruction changes dense storage, so wait until traversal is finished.
        for (const auto entity : expired_entities) {
            registry.destroy(entity);
        }
    }
}
