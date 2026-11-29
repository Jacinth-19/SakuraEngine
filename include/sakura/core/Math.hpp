#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace sakura {

struct Vec2 {
    float x{0.0f};
    float y{0.0f};
};

struct Vec3 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

struct alignas(16) Vec4 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float w{0.0f};
};

struct alignas(16) UVec4 {
    unsigned int x{0};
    unsigned int y{0};
    unsigned int z{0};
    unsigned int w{0};
};

// Column-major storage, matching GLSL's default mat4 layout. m(row, column)
// deliberately hides the storage order from callers.
struct alignas(16) Mat4 {
    std::array<float, 16> elements{};

    float& operator()(std::size_t row, std::size_t column) noexcept {
        return elements[column * 4 + row];
    }
    float operator()(std::size_t row, std::size_t column) const noexcept {
        return elements[column * 4 + row];
    }

    static Mat4 identity() noexcept;
};

constexpr Vec2 makeVec2(float x, float y) noexcept { return {x, y}; }
constexpr Vec3 makeVec3(float x, float y, float z) noexcept { return {x, y, z}; }
constexpr Vec4 makeVec4(float x, float y, float z, float w) noexcept { return {x, y, z, w}; }

constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator-(Vec3 v) noexcept { return {-v.x, -v.y, -v.z}; }
constexpr Vec3 operator*(Vec3 v, float s) noexcept { return {v.x * s, v.y * s, v.z * s}; }
constexpr Vec3 operator*(float s, Vec3 v) noexcept { return v * s; }
constexpr Vec3 operator/(Vec3 v, float s) noexcept { return {v.x / s, v.y / s, v.z / s}; }
constexpr Vec4 operator*(Vec4 v, float s) noexcept { return {v.x * s, v.y * s, v.z * s, v.w * s}; }
constexpr Vec3& operator+=(Vec3& a, Vec3 b) noexcept { a = a + b; return a; }

constexpr float dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}

float length(Vec3 v) noexcept;
Vec3 normalize(Vec3 v) noexcept;
Vec3 mix(Vec3 a, Vec3 b, float t) noexcept;
float clamp(float value, float low, float high) noexcept;
float radians(float degrees) noexcept;

Mat4 operator*(const Mat4& a, const Mat4& b) noexcept;
Mat4 translation(Vec3 position) noexcept;
Mat4 scaling(Vec3 scale) noexcept;
Mat4 rotationX(float radians) noexcept;
Mat4 rotationY(float radians) noexcept;
Mat4 rotationZ(float radians) noexcept;
Mat4 perspective(float verticalFovRadians, float aspect, float nearPlane, float farPlane) noexcept;
Mat4 orthographic(float left, float right, float bottom, float top, float nearPlane, float farPlane) noexcept;
Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up) noexcept;

} // namespace sakura
