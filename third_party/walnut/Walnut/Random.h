#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <random>

#include "sakura/core/Math.hpp"

namespace Walnut {

class Random {
public:
    static void Init() {
        s_RandomEngine.seed(std::random_device()());
    }

    static uint32_t UInt() {
        return s_Distribution(s_RandomEngine);
    }

    static uint32_t UInt(uint32_t min, uint32_t max) {
        return min + (s_Distribution(s_RandomEngine) % (max - min + 1));
    }

    static float Float() {
        return static_cast<float>(s_Distribution(s_RandomEngine)) /
               static_cast<float>(std::numeric_limits<uint32_t>::max());
    }

    static sakura::Vec3 Vec3() {
        return {Float(), Float(), Float()};
    }

    static sakura::Vec3 Vec3(float min, float max) {
        return {
            Float() * (max - min) + min,
            Float() * (max - min) + min,
            Float() * (max - min) + min};
    }

    static sakura::Vec3 InUnitSphere() {
        return sakura::normalize(Vec3(-1.0f, 1.0f));
    }

private:
    static std::mt19937 s_RandomEngine;
    static std::uniform_int_distribution<std::mt19937::result_type> s_Distribution;
};

} // namespace Walnut
