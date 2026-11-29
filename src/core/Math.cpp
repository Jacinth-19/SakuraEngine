#include "sakura/core/Math.hpp"

#include <algorithm>
#include <numbers>

namespace sakura {

Mat4 Mat4::identity() noexcept {
    Mat4 result{};
    result(0, 0) = 1.0f;
    result(1, 1) = 1.0f;
    result(2, 2) = 1.0f;
    result(3, 3) = 1.0f;
    return result;
}

float length(Vec3 v) noexcept {
    return std::sqrt(dot(v, v));
}

Vec3 normalize(Vec3 v) noexcept {
    const float magnitude = length(v);
    return magnitude > 1.0e-7f ? v / magnitude : Vec3{0.0f, 0.0f, 0.0f};
}

Vec3 mix(Vec3 a, Vec3 b, float t) noexcept {
    return a * (1.0f - t) + b * t;
}

float clamp(float value, float low, float high) noexcept {
    return std::max(low, std::min(value, high));
}

float radians(float degrees) noexcept {
    return degrees * (std::numbers::pi_v<float> / 180.0f);
}

Mat4 operator*(const Mat4& a, const Mat4& b) noexcept {
    Mat4 result{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            for (std::size_t inner = 0; inner < 4; ++inner) {
                result(row, column) += a(row, inner) * b(inner, column);
            }
        }
    }
    return result;
}

Mat4 translation(Vec3 position) noexcept {
    Mat4 result = Mat4::identity();
    result(0, 3) = position.x;
    result(1, 3) = position.y;
    result(2, 3) = position.z;
    return result;
}

Mat4 scaling(Vec3 scale) noexcept {
    Mat4 result = Mat4::identity();
    result(0, 0) = scale.x;
    result(1, 1) = scale.y;
    result(2, 2) = scale.z;
    return result;
}

Mat4 rotationX(float angle) noexcept {
    Mat4 result = Mat4::identity();
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    result(1, 1) = c;
    result(1, 2) = -s;
    result(2, 1) = s;
    result(2, 2) = c;
    return result;
}

Mat4 rotationY(float angle) noexcept {
    Mat4 result = Mat4::identity();
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    result(0, 0) = c;
    result(0, 2) = s;
    result(2, 0) = -s;
    result(2, 2) = c;
    return result;
}

Mat4 rotationZ(float angle) noexcept {
    Mat4 result = Mat4::identity();
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    result(0, 0) = c;
    result(0, 1) = -s;
    result(1, 0) = s;
    result(1, 1) = c;
    return result;
}

Mat4 perspective(float verticalFovRadians, float aspect, float nearPlane, float farPlane) noexcept {
    Mat4 result{};
    const float safeAspect = std::max(aspect, 1.0e-4f);
    const float f = 1.0f / std::tan(verticalFovRadians * 0.5f);
    result(0, 0) = f / safeAspect;
    // Vulkan's positive-height viewport points down in framebuffer space. This
    // flip keeps world-up at the top of the image and matches the shader UVs.
    result(1, 1) = -f;
    result(2, 2) = farPlane / (nearPlane - farPlane);
    result(2, 3) = (farPlane * nearPlane) / (nearPlane - farPlane);
    result(3, 2) = -1.0f;
    return result;
}

Mat4 orthographic(float left, float right, float bottom, float top, float nearPlane, float farPlane) noexcept {
    Mat4 result = Mat4::identity();
    const float width = std::max(right - left, 1.0e-5f);
    const float height = std::max(top - bottom, 1.0e-5f);
    const float depth = std::max(farPlane - nearPlane, 1.0e-5f);
    result(0, 0) = 2.0f / width;
    result(0, 3) = -(right + left) / width;
    result(1, 1) = -2.0f / height;
    result(1, 3) = (top + bottom) / height;
    result(2, 2) = -1.0f / depth;
    result(2, 3) = -nearPlane / depth;
    return result;
}

Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up) noexcept {
    const Vec3 forward = normalize(target - eye);
    Vec3 side = normalize(cross(forward, up));
    if (length(side) < 1.0e-5f) {
        side = normalize(cross(forward, Vec3{0.0f, 0.0f, 1.0f}));
    }
    const Vec3 correctedUp = cross(side, forward);

    Mat4 result = Mat4::identity();
    result(0, 0) = side.x;
    result(0, 1) = side.y;
    result(0, 2) = side.z;
    result(1, 0) = correctedUp.x;
    result(1, 1) = correctedUp.y;
    result(1, 2) = correctedUp.z;
    result(2, 0) = -forward.x;
    result(2, 1) = -forward.y;
    result(2, 2) = -forward.z;
    result(0, 3) = -dot(side, eye);
    result(1, 3) = -dot(correctedUp, eye);
    result(2, 3) = dot(forward, eye);
    return result;
}

} // namespace sakura
