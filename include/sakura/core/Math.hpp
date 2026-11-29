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

// Unit quaternion (x, y, z, w) with w = scalar part, matching glTF / VRM / Wicked Engine.
struct Quat {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float w{1.0f};

    static constexpr Quat identity() noexcept { return {0.0f, 0.0f, 0.0f, 1.0f}; }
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

constexpr Vec2 operator+(Vec2 a, Vec2 b) noexcept { return {a.x + b.x, a.y + b.y}; }
constexpr Vec2 operator-(Vec2 a, Vec2 b) noexcept { return {a.x - b.x, a.y - b.y}; }
constexpr Vec2 operator*(Vec2 v, float s) noexcept { return {v.x * s, v.y * s}; }

constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator-(Vec3 v) noexcept { return {-v.x, -v.y, -v.z}; }
constexpr Vec3 operator*(Vec3 v, float s) noexcept { return {v.x * s, v.y * s, v.z * s}; }
constexpr Vec3 operator*(float s, Vec3 v) noexcept { return v * s; }
constexpr Vec3 operator*(Vec3 a, Vec3 b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr Vec3 operator/(Vec3 v, float s) noexcept { return {v.x / s, v.y / s, v.z / s}; }
constexpr Vec3& operator+=(Vec3& a, Vec3 b) noexcept { a = a + b; return a; }
constexpr Vec3& operator-=(Vec3& a, Vec3 b) noexcept { a = a - b; return a; }
constexpr Vec3& operator*=(Vec3& a, float s) noexcept { a = a * s; return a; }

constexpr Vec4 operator+(Vec4 a, Vec4 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
constexpr Vec4 operator-(Vec4 a, Vec4 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; }
constexpr Vec4 operator*(Vec4 v, float s) noexcept { return {v.x * s, v.y * s, v.z * s, v.w * s}; }
constexpr Vec4 operator*(Vec4 a, Vec4 b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w}; }

constexpr float dot(Vec2 a, Vec2 b) noexcept { return a.x * b.x + a.y * b.y; }
constexpr float dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr float dot(Vec4 a, Vec4 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}

float length(Vec2 v) noexcept;
float length(Vec3 v) noexcept;
Vec3 normalize(Vec3 v) noexcept;
Vec3 mix(Vec3 a, Vec3 b, float t) noexcept;
Vec4 mix(Vec4 a, Vec3 b, float t) noexcept = delete;
Vec4 mix(Vec4 a, Vec4 b, float t) noexcept;
float lerp(float a, float b, float t) noexcept;
inline float mix(float a, float b, float t) noexcept { return lerp(a, b, t); }
inline Vec3 lerp(Vec3 a, Vec3 b, float t) noexcept { return mix(a, b, t); }
inline Vec4 lerp(Vec4 a, Vec4 b, float t) noexcept { return mix(a, b, t); }
constexpr Vec3 reflect(Vec3 i, Vec3 n) noexcept { return i - n * (2.0f * dot(n, i)); }
float clamp(float value, float low, float high) noexcept;
float saturate(float value) noexcept;
float smoothstep(float edge0, float edge1, float x) noexcept;
float radians(float degrees) noexcept;
float degrees(float radiansValue) noexcept;

Quat normalize(Quat q) noexcept;
Quat operator*(Quat a, Quat b) noexcept;
Quat quatFromAxisAngle(Vec3 unitAxis, float angleRadians) noexcept;
Quat quatFromEulerXYZ(Vec3 eulerRadians) noexcept;
Quat quatFromToRotation(Vec3 fromUnit, Vec3 toUnit) noexcept;
Quat slerp(Quat a, Quat b, float t) noexcept;
Vec3 rotateVec3(Quat q, Vec3 v) noexcept;
Mat4 quatToMat4(Quat q) noexcept;

Mat4 operator*(const Mat4& a, const Mat4& b) noexcept;
Vec4 operator*(const Mat4& m, Vec4 v) noexcept;
Vec3 transformPoint(const Mat4& m, Vec3 p) noexcept;
Vec3 transformDirection(const Mat4& m, Vec3 d) noexcept;
Mat4 inverse(const Mat4& m) noexcept;
Mat4 transpose(const Mat4& m) noexcept;

Mat4 translation(Vec3 position) noexcept;
Mat4 scaling(Vec3 scale) noexcept;
Mat4 rotationX(float radians) noexcept;
Mat4 rotationY(float radians) noexcept;
Mat4 rotationZ(float radians) noexcept;
Mat4 perspective(float verticalFovRadians, float aspect, float nearPlane, float farPlane) noexcept;
Mat4 orthographic(float left, float right, float bottom, float top, float nearPlane, float farPlane) noexcept;
Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up) noexcept;

} // namespace sakura
