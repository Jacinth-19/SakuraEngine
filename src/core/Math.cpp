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

float length(Vec2 v) noexcept {
    return std::sqrt(dot(v, v));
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

Vec4 mix(Vec4 a, Vec4 b, float t) noexcept {
    return a * (1.0f - t) + b * t;
}

float lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

float clamp(float value, float low, float high) noexcept {
    return std::max(low, std::min(value, high));
}

float saturate(float value) noexcept {
    return clamp(value, 0.0f, 1.0f);
}

float smoothstep(float edge0, float edge1, float x) noexcept {
    if (std::abs(edge1 - edge0) < 1.0e-7f) {
        return x < edge0 ? 0.0f : 1.0f;
    }
    const float t = saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

float radians(float degreesValue) noexcept {
    return degreesValue * (std::numbers::pi_v<float> / 180.0f);
}

float degrees(float radiansValue) noexcept {
    return radiansValue * (180.0f / std::numbers::pi_v<float>);
}

Quat normalize(Quat q) noexcept {
    const float mag = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (mag < 1.0e-7f) return Quat::identity();
    const float inv = 1.0f / mag;
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

Quat operator*(Quat a, Quat b) noexcept {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

Quat quatFromAxisAngle(Vec3 unitAxis, float angleRadians) noexcept {
    const Vec3 a = normalize(unitAxis);
    if (length(a) < 1.0e-6f) return Quat::identity();
    const float half = angleRadians * 0.5f;
    const float s = std::sin(half);
    return normalize({a.x * s, a.y * s, a.z * s, std::cos(half)});
}

Quat quatFromEulerXYZ(Vec3 eulerRadians) noexcept {
    const Quat qx = quatFromAxisAngle({1.0f, 0.0f, 0.0f}, eulerRadians.x);
    const Quat qy = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, eulerRadians.y);
    const Quat qz = quatFromAxisAngle({0.0f, 0.0f, 1.0f}, eulerRadians.z);
    return normalize(qz * (qy * qx));
}

Quat quatFromToRotation(Vec3 fromUnit, Vec3 toUnit) noexcept {
    const Vec3 f = normalize(fromUnit);
    const Vec3 t = normalize(toUnit);
    const float cosTheta = clamp(dot(f, t), -1.0f, 1.0f);
    if (cosTheta > 0.99995f) {
        return Quat::identity();
    }
    if (cosTheta < -0.99995f) {
        Vec3 ortho = cross({1.0f, 0.0f, 0.0f}, f);
        if (length(ortho) < 1.0e-4f) {
            ortho = cross({0.0f, 1.0f, 0.0f}, f);
        }
        return quatFromAxisAngle(normalize(ortho), std::numbers::pi_v<float>);
    }
    const Vec3 axis = cross(f, t);
    return normalize({axis.x, axis.y, axis.z, 1.0f + cosTheta});
}

Quat slerp(Quat a, Quat b, float t) noexcept {
    t = saturate(t);
    a = normalize(a);
    b = normalize(b);
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0.0f) {
        b = {-b.x, -b.y, -b.z, -b.w};
        d = -d;
    }
    if (d > 0.9995f) {
        return normalize({
            lerp(a.x, b.x, t),
            lerp(a.y, b.y, t),
            lerp(a.z, b.z, t),
            lerp(a.w, b.w, t),
        });
    }
    const float theta0 = std::acos(clamp(d, -1.0f, 1.0f));
    const float theta = theta0 * t;
    const float sinTheta = std::sin(theta);
    const float sinTheta0 = std::sin(theta0);
    const float s0 = std::cos(theta) - d * sinTheta / sinTheta0;
    const float s1 = sinTheta / sinTheta0;
    return normalize({
        s0 * a.x + s1 * b.x,
        s0 * a.y + s1 * b.y,
        s0 * a.z + s1 * b.z,
        s0 * a.w + s1 * b.w,
    });
}

Vec3 rotateVec3(Quat q, Vec3 v) noexcept {
    const Vec3 u{q.x, q.y, q.z};
    const float s = q.w;
    return 2.0f * dot(u, v) * u + (s * s - dot(u, u)) * v + 2.0f * s * cross(u, v);
}

Mat4 quatToMat4(Quat q) noexcept {
    q = normalize(q);
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;

    Mat4 m = Mat4::identity();
    m(0, 0) = 1.0f - 2.0f * (yy + zz);
    m(0, 1) = 2.0f * (xy - wz);
    m(0, 2) = 2.0f * (xz + wy);

    m(1, 0) = 2.0f * (xy + wz);
    m(1, 1) = 1.0f - 2.0f * (xx + zz);
    m(1, 2) = 2.0f * (yz - wx);

    m(2, 0) = 2.0f * (xz - wy);
    m(2, 1) = 2.0f * (yz + wx);
    m(2, 2) = 1.0f - 2.0f * (xx + yy);
    return m;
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

Vec4 operator*(const Mat4& m, Vec4 v) noexcept {
    return {
        m(0, 0) * v.x + m(0, 1) * v.y + m(0, 2) * v.z + m(0, 3) * v.w,
        m(1, 0) * v.x + m(1, 1) * v.y + m(1, 2) * v.z + m(1, 3) * v.w,
        m(2, 0) * v.x + m(2, 1) * v.y + m(2, 2) * v.z + m(2, 3) * v.w,
        m(3, 0) * v.x + m(3, 1) * v.y + m(3, 2) * v.z + m(3, 3) * v.w,
    };
}

Vec3 transformPoint(const Mat4& m, Vec3 p) noexcept {
    const Vec4 r = m * Vec4{p.x, p.y, p.z, 1.0f};
    const float invW = std::abs(r.w) > 1.0e-7f ? (1.0f / r.w) : 1.0f;
    return {r.x * invW, r.y * invW, r.z * invW};
}

Vec3 transformDirection(const Mat4& m, Vec3 d) noexcept {
    const Vec4 r = m * Vec4{d.x, d.y, d.z, 0.0f};
    return {r.x, r.y, r.z};
}

Mat4 transpose(const Mat4& m) noexcept {
    Mat4 r{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t col = 0; col < 4; ++col) {
            r(row, col) = m(col, row);
        }
    }
    return r;
}

Mat4 inverse(const Mat4& m) noexcept {
    const auto& e = m.elements;
    std::array<float, 16> inv{};

    inv[0] = e[5] * e[10] * e[15] - e[5] * e[11] * e[14] - e[9] * e[6] * e[15] +
             e[9] * e[7] * e[14] + e[13] * e[6] * e[11] - e[13] * e[7] * e[10];
    inv[4] = -e[4] * e[10] * e[15] + e[4] * e[11] * e[14] + e[8] * e[6] * e[15] -
             e[8] * e[7] * e[14] - e[12] * e[6] * e[11] + e[12] * e[7] * e[10];
    inv[8] = e[4] * e[9] * e[15] - e[4] * e[11] * e[13] - e[8] * e[5] * e[15] +
             e[8] * e[7] * e[13] + e[12] * e[5] * e[11] - e[12] * e[7] * e[9];
    inv[12] = -e[4] * e[9] * e[14] + e[4] * e[10] * e[13] + e[8] * e[5] * e[14] -
              e[8] * e[6] * e[13] - e[12] * e[5] * e[10] + e[12] * e[6] * e[9];

    inv[1] = -e[1] * e[10] * e[15] + e[1] * e[11] * e[14] + e[9] * e[2] * e[15] -
             e[9] * e[3] * e[14] - e[13] * e[2] * e[11] + e[13] * e[3] * e[10];
    inv[5] = e[0] * e[10] * e[15] - e[0] * e[11] * e[14] - e[8] * e[2] * e[15] +
             e[8] * e[3] * e[14] + e[12] * e[2] * e[11] - e[12] * e[3] * e[10];
    inv[9] = -e[0] * e[9] * e[15] + e[0] * e[11] * e[13] + e[8] * e[1] * e[15] -
             e[8] * e[3] * e[13] - e[12] * e[1] * e[11] + e[12] * e[3] * e[9];
    inv[13] = e[0] * e[9] * e[14] - e[0] * e[10] * e[13] - e[8] * e[1] * e[14] +
              e[8] * e[2] * e[13] + e[12] * e[1] * e[10] - e[12] * e[2] * e[9];

    inv[2] = e[1] * e[6] * e[15] - e[1] * e[7] * e[14] - e[5] * e[2] * e[15] +
             e[5] * e[3] * e[14] + e[13] * e[2] * e[7] - e[13] * e[3] * e[6];
    inv[6] = -e[0] * e[6] * e[15] + e[0] * e[7] * e[14] + e[4] * e[2] * e[15] -
             e[4] * e[3] * e[14] - e[12] * e[2] * e[7] + e[12] * e[3] * e[6];
    inv[10] = e[0] * e[5] * e[15] - e[0] * e[7] * e[13] - e[4] * e[1] * e[15] +
              e[4] * e[3] * e[13] + e[12] * e[1] * e[7] - e[12] * e[3] * e[5];
    inv[14] = -e[0] * e[5] * e[14] + e[0] * e[6] * e[13] + e[4] * e[1] * e[14] -
              e[4] * e[2] * e[13] - e[12] * e[1] * e[6] + e[12] * e[2] * e[5];

    inv[3] = -e[1] * e[6] * e[11] + e[1] * e[7] * e[10] + e[5] * e[2] * e[11] -
             e[5] * e[3] * e[10] - e[9] * e[2] * e[7] + e[9] * e[3] * e[6];
    inv[7] = e[0] * e[6] * e[11] - e[0] * e[7] * e[10] - e[4] * e[2] * e[11] +
             e[4] * e[3] * e[10] + e[8] * e[2] * e[7] - e[8] * e[3] * e[6];
    inv[11] = -e[0] * e[5] * e[11] + e[0] * e[7] * e[9] + e[4] * e[1] * e[11] -
              e[4] * e[3] * e[9] - e[8] * e[1] * e[7] + e[8] * e[3] * e[5];
    inv[15] = e[0] * e[5] * e[10] - e[0] * e[6] * e[9] - e[4] * e[1] * e[10] +
              e[4] * e[2] * e[9] + e[8] * e[1] * e[6] - e[8] * e[2] * e[5];

    const float det = e[0] * inv[0] + e[1] * inv[4] + e[2] * inv[8] + e[3] * inv[12];
    if (std::abs(det) < 1.0e-9f) {
        return Mat4::identity();
    }
    const float invDet = 1.0f / det;
    Mat4 out{};
    for (std::size_t i = 0; i < 16; ++i) {
        out.elements[i] = inv[i] * invDet;
    }
    return out;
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
