// File: Engine/Core/MathAndVulkanRAII.hpp
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>
#include <array>
#include <string>
#include <memory>
#include <algorithm>
#include <numbers>
#include <stdexcept>
#include <cstring>

namespace SpaceEngine::Core {

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    constexpr Vec2() = default;
    constexpr Vec2(float _x, float _y) : x(_x), y(_y) {}
    constexpr Vec2 operator+(const Vec2& r) const { return {x + r.x, y + r.y}; }
    constexpr Vec2 operator-(const Vec2& r) const { return {x - r.x, y - r.y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float _x, float _y, float _z) : x(_x), y(_y), z(_z) {}

    constexpr Vec3 operator+(const Vec3& r) const { return {x + r.x, y + r.y, z + r.z}; }
    constexpr Vec3 operator-(const Vec3& r) const { return {x - r.x, y - r.y, z - r.z}; }
    constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    constexpr Vec3& operator+=(const Vec3& r) { x += r.x; y += r.y; z += r.z; return *this; }
    constexpr Vec3& operator-=(const Vec3& r) { x -= r.x; y -= r.y; z -= r.z; return *this; }
    constexpr Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }

    constexpr float dot(const Vec3& r) const { return x * r.x + y * r.y + z * r.z; }
    constexpr Vec3 cross(const Vec3& r) const {
        return {
            y * r.z - z * r.y,
            z * r.x - x * r.z,
            x * r.y - y * r.x
        };
    }
    float lengthSq() const { return x * x + y * y + z * z; }
    float length() const { return std::sqrt(lengthSq()); }
    Vec3 normalized() const {
        float len = length();
        return (len > 1e-6f) ? (*this / len) : Vec3{0.0f, 0.0f, 0.0f};
    }
    Vec3 abs() const { return {std::fabs(x), std::fabs(y), std::fabs(z)}; }

    static Vec3 min(const Vec3& a, const Vec3& b) {
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
    }
    static Vec3 max(const Vec3& a, const Vec3& b) {
        return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
    }
};

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    constexpr Vec4() = default;
    constexpr Vec4(float _x, float _y, float _z, float _w) : x(_x), y(_y), z(_z), w(_w) {}
    constexpr Vec4(const Vec3& v, float _w) : x(v.x), y(v.y), z(v.z), w(_w) {}
};

struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    constexpr Quat() = default;
    constexpr Quat(float _x, float _y, float _z, float _w) : x(_x), y(_y), z(_z), w(_w) {}

    Quat normalized() const {
        float n = std::sqrt(x * x + y * y + z * z + w * w);
        return (n > 1e-6f) ? Quat{x / n, y / n, z / n, w / n} : Quat{};
    }

    Vec3 rotate(const Vec3& v) const {
        Vec3 u{x, y, z};
        float s = w;
        return u * (2.0f * u.dot(v)) + v * (s * s - u.dot(u)) + u.cross(v) * (2.0f * s);
    }
};

struct Mat4 {
    std::array<float, 16> m{};

    static Mat4 identity() {
        Mat4 res{};
        res.m[0] = 1.0f; res.m[5] = 1.0f; res.m[10] = 1.0f; res.m[15] = 1.0f;
        return res;
    }

    static Mat4 translation(const Vec3& t) {
        Mat4 res = identity();
        res.m[12] = t.x; res.m[13] = t.y; res.m[14] = t.z;
        return res;
    }

    Vec4 multiply(const Vec4& v) const {
        return {
            m[0] * v.x + m[4] * v.y + m[8]  * v.z + m[12] * v.w,
            m[1] * v.x + m[5] * v.y + m[9]  * v.z + m[13] * v.w,
            m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
            m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w
        };
    }
};

struct AABB {
    Vec3 min{1e30f, 1e30f, 1e30f};
    Vec3 max{-1e30f, -1e30f, -1e30f};

    void expand(const Vec3& p) {
        min = Vec3::min(min, p);
        max = Vec3::max(max, p);
    }

    Vec3 center() const { return (min + max) * 0.5f; }
    Vec3 extents() const { return (max - min) * 0.5f; }

    bool intersects(const AABB& other) const {
        return (min.x <= other.max.x && max.x >= other.min.x) &&
               (min.y <= other.max.y && max.y >= other.min.y) &&
               (min.z <= other.max.z && max.z >= other.min.z);
    }
};

struct Vertex {
    Vec3 position;
    Vec3 normal;
    Vec2 uv;
};

// RAII-обертка над аппаратным буфером Vulkan 1.3 (с поддержкой Buffer Device Address)
template <typename T>
class VulkanBufferRAII {
public:
    VulkanBufferRAII() = default;
    explicit VulkanBufferRAII(std::size_t count) : m_data(count) {
        m_deviceAddress = reinterpret_cast<std::uint64_t>(m_data.data());
    }
    VulkanBufferRAII(const std::vector<T>& src) : m_data(src) {
        m_deviceAddress = reinterpret_cast<std::uint64_t>(m_data.data());
    }

    VulkanBufferRAII(const VulkanBufferRAII&) = delete;
    VulkanBufferRAII& operator=(const VulkanBufferRAII&) = delete;

    VulkanBufferRAII(VulkanBufferRAII&& other) noexcept
        : m_data(std::move(other.m_data)), m_deviceAddress(other.m_deviceAddress) {
        other.m_deviceAddress = 0;
    }

    VulkanBufferRAII& operator=(VulkanBufferRAII&& other) noexcept {
        if (this != &other) {
            m_data = std::move(other.m_data);
            m_deviceAddress = other.m_deviceAddress;
            other.m_deviceAddress = 0;
        }
        return *this;
    }

    ~VulkanBufferRAII() {
        m_data.clear();
        m_deviceAddress = 0;
    }

    void upload(const std::vector<T>& src) {
        m_data = src;
        m_deviceAddress = reinterpret_cast<std::uint64_t>(m_data.data());
    }

    std::vector<T>& mappedData() { return m_data; }
    const std::vector<T>& mappedData() const { return m_data; }
    std::uint64_t deviceAddress() const { return m_deviceAddress; }
    std::size_t size() const { return m_data.size(); }

private:
    std::vector<T> m_data;
    std::uint64_t m_deviceAddress = 0;
};

} // namespace SpaceEngine::Core