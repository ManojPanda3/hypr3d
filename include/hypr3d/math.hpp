#pragma once

#include <array>
#include <cmath>

namespace hypr3d {

inline constexpr double PI = 3.14159265358979323846;

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    Vec2 operator+(const Vec2& other) const { return {x + other.x, y + other.y}; }
    Vec2 operator-(const Vec2& other) const { return {x - other.x, y - other.y}; }
    Vec2 operator*(double scalar) const { return {x * scalar, y * scalar}; }
    Vec2 operator/(double scalar) const { return {x / scalar, y / scalar}; }
    Vec2& operator+=(const Vec2& other) { x += other.x; y += other.y; return *this; }
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    Vec3 operator+(const Vec3& other) const {
        return {x + other.x, y + other.y, z + other.z};
    }
    Vec3 operator-(const Vec3& other) const {
        return {x - other.x, y - other.y, z - other.z};
    }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(double scalar) const { return {x * scalar, y * scalar, z * scalar}; }
    Vec3 operator/(double scalar) const { return {x / scalar, y / scalar, z / scalar}; }
    Vec3& operator+=(const Vec3& other) { x += other.x; y += other.y; z += other.z; return *this; }
    Vec3& operator-=(const Vec3& other) { x -= other.x; y -= other.y; z -= other.z; return *this; }
    Vec3& operator*=(double scalar) { x *= scalar; y *= scalar; z *= scalar; return *this; }

    double dot(const Vec3& other) const { return x * other.x + y * other.y + z * other.z; }
    Vec3 cross(const Vec3& other) const {
        return {y * other.z - z * other.y,
                z * other.x - x * other.z,
                x * other.y - y * other.x};
    }
    double lengthSquared() const { return dot(*this); }
    double length() const { return std::sqrt(lengthSquared()); }
    Vec3 normalized() const {
        const double len = length();
        if (len <= 1e-12) return {0.0, 0.0, 0.0};
        return *this / len;
    }
};

inline Vec3 operator*(double scalar, const Vec3& v) { return v * scalar; }

inline double clamp01(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline Vec2 lerp(const Vec2& a, const Vec2& b, double t) { return a + (b - a) * t; }
inline Vec3 lerp(const Vec3& a, const Vec3& b, double t) { return a + (b - a) * t; }

/// Column-vector convention: transforms are applied as M * v (v.w = 1).
struct Mat4 {
    std::array<double, 16> m{};

    static Mat4 identity() {
        Mat4 result;
        result.m[0] = result.m[5] = result.m[10] = result.m[15] = 1.0;
        return result;
    }
    static Mat4 translation(const Vec3& t) {
        Mat4 result = identity();
        result.m[3] = t.x;
        result.m[7] = t.y;
        result.m[11] = t.z;
        return result;
    }
    static Mat4 scaling(const Vec3& s) {
        Mat4 result;
        result.m[0] = s.x;
        result.m[5] = s.y;
        result.m[10] = s.z;
        result.m[15] = 1.0;
        return result;
    }
    static Mat4 rotationX(double degrees);
    static Mat4 rotationY(double degrees);
    static Mat4 rotationZ(double degrees);
    static Mat4 rotation(const Vec3& degreesXYZ) {
        return rotationZ(degreesXYZ.z) * rotationY(degreesXYZ.y) * rotationX(degreesXYZ.x);
    }
    static Mat4 mirrorX() { return scaling({-1.0, 1.0, 1.0}); }
    static Mat4 mirrorY() { return scaling({1.0, -1.0, 1.0}); }
    static Mat4 mirrorZ() { return scaling({1.0, 1.0, -1.0}); }

    Mat4 operator*(const Mat4& other) const {
        Mat4 result;
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                double sum = 0.0;
                for (int k = 0; k < 4; ++k) {
                    sum += m[k * 4 + row] * other.m[col * 4 + k];
                }
                result.m[col * 4 + row] = sum;
            }
        }
        return result;
    }

    Vec3 transformPoint(const Vec3& p) const {
        return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
                m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
                m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
    }
    Vec3 transformDirection(const Vec3& d) const {
        return {m[0] * d.x + m[4] * d.y + m[8] * d.z,
                m[1] * d.x + m[5] * d.y + m[9] * d.z,
                m[2] * d.x + m[6] * d.y + m[10] * d.z};
    }
    bool isIdentity() const {
        const Mat4 id = identity();
        for (std::size_t i = 0; i < 16; ++i) {
            if (std::fabs(m[i] - id.m[i]) > 1e-12) return false;
        }
        return true;
    }
};

}  // namespace hypr3d
