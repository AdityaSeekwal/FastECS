#include <ecs/components.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

struct Color {
    float r{}, g{}, b{}, a{};
};

struct EntityData {
    ecs::Position position;
    ecs::Velocity velocity;
    Color color;
};

struct SoAData {
    std::vector<ecs::Position> positions;
    std::vector<ecs::Velocity> velocities;
    std::vector<Color> colors;
};

struct TimingSummary {
    double min_us{};
    double median_us{};
    double max_us{};
};

void move_aos(std::vector<EntityData>& data, float dt) {
    for (auto& item : data) {
        item.position.x += item.velocity.x * dt;
        item.position.y += item.velocity.y * dt;
    }
}

void move_soa(SoAData& data, float dt) {
    for (std::size_t i = 0; i < data.positions.size(); ++i) {
        data.positions[i].x += data.velocities[i].x * dt;
        data.positions[i].y += data.velocities[i].y * dt;
    }
}

double time_aos(std::vector<EntityData>& data, std::size_t passes, float dt) {
    const auto start = std::chrono::steady_clock::now();

    for (std::size_t step = 0; step < passes; ++step) {
        move_aos(data, dt);
    }

    const auto end = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::micro>(end - start).count();
}

double time_soa(SoAData& data, std::size_t passes, float dt) {
    const auto start = std::chrono::steady_clock::now();

    for (std::size_t step = 0; step < passes; ++step) {
        move_soa(data, dt);
    }

    const auto end = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::micro>(end - start).count();
}

TimingSummary summarize(std::vector<double> samples) {
    if (samples.empty()) {
        throw std::invalid_argument("Cannot summarize timings: no samples");
    }

    // Sort a copy so the original measurements retain their acquisition order.
    std::sort(samples.begin(), samples.end());
    const std::size_t middle = samples.size() / 2;
    double median_us = samples[middle];

    if (samples.size() % 2 == 0) {
        median_us = (samples[middle - 1] + samples[middle]) / 2.0;
    }

    return TimingSummary{samples.front(), median_us, samples.back()};
}

int run_case(std::size_t count, std::size_t passes) {
    const float dt = 0.5f;
    const std::size_t sample_count = 10;

    std::vector<double> aos_samples;
    std::vector<double> soa_samples;
    aos_samples.reserve(sample_count);
    soa_samples.reserve(sample_count);

    std::cout << "\nLayout case: " << count << " objects\n";
    std::cout << "Position bytes: " << sizeof(ecs::Position) << '\n';
    std::cout << "Velocity bytes: " << sizeof(ecs::Velocity) << '\n';
    std::cout << "Color bytes: " << sizeof(Color) << '\n';
    std::cout << "EntityData bytes: " << sizeof(EntityData) << '\n';
    std::cout << "Objects per layout: " << count << '\n';
    std::cout << "Timed passes per layout: " << passes << '\n';
    std::cout << "Timed object updates per layout: " << count * passes << '\n';
    std::cout << std::fixed << std::setprecision(3);

    for (std::size_t sample = 0; sample < sample_count; ++sample) {
        // Recreate the same initial values before every sample, outside timing.
        std::vector<EntityData> aos;
        SoAData soa;

        aos.reserve(count);
        soa.positions.reserve(count);
        soa.velocities.reserve(count);
        soa.colors.reserve(count);

        for (std::size_t i = 0; i < count; ++i) {
            const float index = static_cast<float>(i);
            const auto position = ecs::Position{10.0f * index, 20.0f * index};
            const auto velocity = ecs::Velocity{1.0f, 2.0f};
            const auto color = Color{1.0f, 0.0f, 0.0f, 1.0f};
            aos.push_back({position, velocity, color});
            soa.positions.push_back(position);
            soa.velocities.push_back(velocity);
            soa.colors.push_back(color);
        }

        if (aos.size() != count ||
            aos.size() != soa.positions.size() ||
            aos.size() != soa.velocities.size() ||
            aos.size() != soa.colors.size()) {
            std::cerr << "Cannot update movement: AoS and all SoA vectors must have "
                         "the requested size\n";
            return 1;
        }

        // Apply equal warm-up work before measuring either layout.
        move_aos(aos, dt);
        move_soa(soa, dt);

        double aos_us = 0.0;
        double soa_us = 0.0;
        const bool aos_first = sample % 2 == 0;

        if (aos_first) {
            aos_us = time_aos(aos, passes, dt);
            soa_us = time_soa(soa, passes, dt);
        } else {
            soa_us = time_soa(soa, passes, dt);
            aos_us = time_aos(aos, passes, dt);
        }

        // Validate and consume every sample after both timed regions.
        double aos_checksum = 0.0;
        double soa_checksum = 0.0;

        for (std::size_t i = 0; i < soa.positions.size(); ++i) {
            if (aos[i].position.x != soa.positions[i].x ||
                aos[i].position.y != soa.positions[i].y) {
                std::cerr << "Movement results differ in sample " << sample + 1
                          << " at index " << i << '\n';
                return 1;
            }

            aos_checksum += static_cast<double>(aos[i].position.x) + aos[i].position.y;
            soa_checksum += static_cast<double>(soa.positions[i].x) + soa.positions[i].y;
        }

        aos_samples.push_back(aos_us);
        soa_samples.push_back(soa_us);

        std::cout << "\nSample " << sample + 1 << " ("
                  << (aos_first ? "AoS -> SoA" : "SoA -> AoS") << ")\n";
        std::cout << "Movement results match\n";
        std::cout << "AoS batch time (us): " << aos_us << '\n';
        std::cout << "SoA batch time (us): " << soa_us << '\n';
        std::cout << "AoS checksum: " << aos_checksum << '\n';
        std::cout << "SoA checksum: " << soa_checksum << '\n';
    }

    std::cout << "\nCollected AoS samples: " << aos_samples.size() << '\n';
    std::cout << "Collected SoA samples: " << soa_samples.size() << '\n';

    const auto aos_summary = summarize(aos_samples);
    const auto soa_summary = summarize(soa_samples);

    std::cout << "\nSummary (microseconds per batch, " << sample_count << " samples)\n";
    std::cout << "AoS min / median / max: " << aos_summary.min_us << " / "
              << aos_summary.median_us << " / " << aos_summary.max_us << '\n';
    std::cout << "SoA min / median / max: " << soa_summary.min_us << " / "
              << soa_summary.median_us << " / " << soa_summary.max_us << '\n';
    return 0;
}

int main() {
    const std::vector<std::size_t> sizes{1'000, 10'000, 100'000};
    const std::size_t updates_per_sample = 100'000'000;

    for (const auto count : sizes) {
        const std::size_t passes = updates_per_sample / count;
        if (run_case(count, passes) != 0) {
            return 1;
        }
    }

    return 0;
}
