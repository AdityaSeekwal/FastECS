#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <ecs/registry.hpp>
#include <ecs/components.hpp>
#include <ecs/systems.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numbers>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

// Declared before the window/renderer owners so SDL outlives both resources.
struct SDLShutdown {
    ~SDLShutdown() { SDL_Quit(); }
};

ecs::Entity spawn_particle(ecs::Registry& reg, ecs::Position position,
                           ecs::Velocity velocity, ecs::Color color) {
    const auto entity = reg.create();
    reg.add<ecs::Position>(entity, position);
    reg.add<ecs::Velocity>(entity, velocity);
    reg.add<ecs::Color>(entity, color);
    return entity;
}

void spawn_initial_particles(ecs::Registry& reg, std::uint32_t seed = std::random_device{}()) {
    std::mt19937 random{seed};
    std::uniform_real_distribution<float> random_x{20.0f, 979.0f};
    std::uniform_real_distribution<float> random_y{20.0f, 679.0f};
    for (int i = 0; i < 0; ++i) {
        const ecs::Position position{random_x(random), random_y(random)};
        const float horizontal = position.x / 999.0f;
        const float vertical = position.y / 699.0f;
        spawn_particle(reg, position,
            {60.0f, 30.0f}, {
                static_cast<std::uint8_t>(60.0f + 195.0f * horizontal),
                static_cast<std::uint8_t>(60.0f + 195.0f * vertical),
                static_cast<std::uint8_t>(255.0f - 75.0f * (horizontal + vertical))
            });
    }
}

constexpr int burst_size = 50000;

void spawn_burst(ecs::Registry& reg, float x, float y, int burst_size) {
    constexpr ecs::Color palette[] = {
        {255, 120, 40}, {255, 210, 80}, {120, 240, 80}, {80, 230, 210},
        {100, 200, 255}, {120, 100, 255}, {220, 100, 255}, {255, 80, 140}
    };

    for (int i = 0; i < burst_size; ++i) {
        const float angle = 2.0f * std::numbers::pi_v<float> * i / burst_size;
        const float speed = 120.0f + 40.0f * (i % 4);
        // const auto entity = 
        spawn_particle(reg, {x, y},
            {std::cos(angle) * speed, std::sin(angle) * speed - 100.0f},
            palette[i % 8]);
        // reg.add<ecs::Lifetime>(entity, {4.0f + 0.25f * (i % 5)});
    }
}

void remove_near(ecs::Registry& reg, float x, float y) {
    std::vector<ecs::Entity> to_destroy;
    reg.each_entity<ecs::Position>(
        [x, y, &to_destroy](ecs::Entity entity, const ecs::Position& position) {
            const float dx = position.x - x;
            const float dy = position.y - y;
            if (dx * dx + dy * dy <= 400.0f) {
                to_destroy.push_back(entity);
            }
        });
    for (const auto entity : to_destroy) {
        reg.destroy(entity);
    }
}

void remove_batch(ecs::Registry& reg, std::size_t limit) {
    std::vector<ecs::Entity> to_destroy;
    reg.each_entity<ecs::Position>(
        [limit, &to_destroy](ecs::Entity entity, const ecs::Position&) {
            if (to_destroy.size() < limit) {
                to_destroy.push_back(entity);
            }
        });
    for (const auto entity : to_destroy) {
        reg.destroy(entity);
    }
}

void clear_scene(ecs::Registry& reg) {
    std::vector<ecs::Entity> to_destroy;
    reg.each_entity<ecs::Position>(
        [&to_destroy](ecs::Entity entity, const ecs::Position&) {
            to_destroy.push_back(entity);
        });
    // Preserve generational identity rules through normal entity destruction.
    for (const auto entity : to_destroy) {
        reg.destroy(entity);
    }
}

void reset_scene(ecs::Registry& reg) {
    clear_scene(reg);
    spawn_initial_particles(reg);
}

} // namespace

int main(int, char*[]) {
    constexpr int width = 1000;
    constexpr int height = 700;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "SDL initialization failed: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }
    SDLShutdown shutdown;

    try {
        using WindowOwner = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
        using RendererOwner = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
        using TextureOwner = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
        WindowOwner window{SDL_CreateWindow(
            "FastECS | FPS: warming up | Arrows Up:Increase Down:Decrease Left:clear Right:reset",
            width, height, 0), SDL_DestroyWindow};
        if (!window) {
            throw std::runtime_error(std::string{"Window creation failed: "} + SDL_GetError());
        }
        RendererOwner renderer_owner{SDL_CreateRenderer(window.get(), nullptr), SDL_DestroyRenderer};
        if (!renderer_owner) {
            throw std::runtime_error(std::string{"Renderer creation failed: "} + SDL_GetError());
        }
        SDL_Renderer* renderer = renderer_owner.get();
        
        const bool vsync_enabled = SDL_SetRenderVSync(renderer, 1);

        TextureOwner frame_texture{SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, width, height), SDL_DestroyTexture};

        if(!frame_texture || !SDL_SetTextureScaleMode(frame_texture.get(), SDL_SCALEMODE_NEAREST)){
            throw std::runtime_error(std::string("Texture creation failed: ") + SDL_GetError());
        }

        std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width)*(height));

        ecs::Registry reg;
        spawn_initial_particles(reg);
        ecs::MovementSystem movement;
        ecs::GravitySystem gravity{100.0f};
        ecs::BoundarySystem boundary{0.0f, 999.0f, 0.0f, 699.0f};
        ecs::LifetimeSystem lifetime;
        constexpr double fixed_dt = 1.0 / 60.0;
        double accumulator = 0.0;
        Uint64 previous_time = SDL_GetTicksNS();
        const double performance_frequency = static_cast<double>(SDL_GetPerformanceFrequency());
        double title_seconds = 0.0;
        double total_update_seconds = 0.0;
        std::size_t title_frames = 0;
        bool paused = false;
        bool gravity_enabled = true;
        bool running = true;
        float mouse_x = 500.0f;
        float mouse_y = 350.0f;

        while (running) {
            bool discard_elapsed = false;
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_EVENT_QUIT ||
                    event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    running = false;
                    break;
                }
                if (event.type == SDL_EVENT_KEY_DOWN) {
                    if (event.key.key == SDLK_ESCAPE) {
                        running = false;
                        break;
                    }
                    // Add/remove batches may repeat while held; toggles do not.
                    if (event.key.key == SDLK_UP) {
                        spawn_burst(reg, mouse_x, mouse_y, burst_size);
                    } else if (event.key.key == SDLK_DOWN) {
                        remove_batch(reg, burst_size);
                    } else if (!event.key.repeat) {
                        if (event.key.key == SDLK_P) {
                            paused = !paused;
                            discard_elapsed = true;
                        } else if (event.key.key == SDLK_G) {
                            gravity_enabled = !gravity_enabled;
                        } else if (event.key.key == SDLK_LEFT) {
                            clear_scene(reg);
                            discard_elapsed = true;
                        } else if (event.key.key == SDLK_SPACE || event.key.key == SDLK_RIGHT) {
                            reset_scene(reg);
                            discard_elapsed = true;
                        }
                    }
                } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
                    mouse_x = std::clamp(event.motion.x, 0.0f, 999.0f);
                    mouse_y = std::clamp(event.motion.y, 0.0f, 699.0f);
                } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    mouse_x = std::clamp(event.button.x, 0.0f, 999.0f);
                    mouse_y = std::clamp(event.button.y, 0.0f, 699.0f);
                    if (event.button.button == SDL_BUTTON_LEFT) {
                        spawn_burst(reg, mouse_x, mouse_y, burst_size);
                    } else if (event.button.button == SDL_BUTTON_RIGHT) {
                        remove_near(reg, mouse_x, mouse_y);
                    }
                }
            }
            if (!running) {
                break;
            }

            const Uint64 now = SDL_GetTicksNS();
            const double elapsed = static_cast<double>(now - previous_time) / 1'000'000'000.0;
            previous_time = now;
            double update_seconds = 0.0;
            if (paused || discard_elapsed) {
                // Resume/reset begins with a fresh clock, with no paused-time debt.
                accumulator = 0.0;
            } else {
                accumulator += std::min(elapsed, 0.25);
                const Uint64 update_start = SDL_GetPerformanceCounter();
                while (accumulator >= fixed_dt) {
                    movement.update(reg, static_cast<float>(fixed_dt));
                    if (gravity_enabled) {
                        gravity.update(reg, static_cast<float>(fixed_dt));
                    }
                    boundary.update(reg);
                    lifetime.update(reg, static_cast<float>(fixed_dt));
                    accumulator -= fixed_dt;
                }
                update_seconds = static_cast<double>(SDL_GetPerformanceCounter() - update_start) /
                                 performance_frequency;
            }

            std::size_t particle_count = 0;
            std::fill(pixels.begin(), pixels.end(), 0u);

            reg.each<ecs::Position, ecs::Color>(
                [&pixels, &particle_count](const ecs::Position& position, const ecs::Color& color){
                    ++particle_count;

                    if(!(position.x >= 0.0f && position.x < width && position.y >=0.0f && position.y < height)){
                        return;
                    }

                    const auto x = static_cast<std::size_t>(position.x);
                    const auto y = static_cast<std::size_t>(position.y);
                    pixels[y * width + x] = (std::uint32_t{color.r} << 16) | (std::uint32_t{color.g} << 8) | (std::uint32_t{color.b});

                });
                
            const bool frame_drawn = SDL_UpdateTexture(frame_texture.get(), nullptr, pixels.data(), width*static_cast<int>(sizeof(std::uint32_t))) &&
                SDL_RenderTexture(renderer, frame_texture.get(), nullptr, nullptr) && SDL_RenderPresent(renderer);
            if (!frame_drawn) {
                throw std::runtime_error(std::string{"Drawing failed: "} + SDL_GetError());
            }

            ++title_frames;
            title_seconds += elapsed;
            total_update_seconds += update_seconds;
            if (title_seconds >= 0.5) {
                std::ostringstream title;
                title << "FastECS | " << std::fixed << std::setprecision(1)
                      << title_frames / title_seconds << " FPS | "
                      << particle_count << " particles | ECS/frame " << std::setprecision(3)
                      << total_update_seconds * 1000.0 / title_frames << " ms | "
                      << (paused ? "Paused" : "Running") << " | Gravity "
                      << (gravity_enabled ? "on" : "off")
                      << " | Arrows Up:Inc Down:Dec Left:clear Right:reset";
                if (!SDL_SetWindowTitle(window.get(), title.str().c_str())) {
                    throw std::runtime_error(std::string{"Title update failed: "} + SDL_GetError());
                }
                title_frames = 0;
                title_seconds = 0.0;
                total_update_seconds = 0.0;
            }
            if(!vsync_enabled){
                SDL_Delay(16);
            }
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
