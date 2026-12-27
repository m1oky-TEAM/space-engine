// File: src/Graphics/SceneRenderer.cpp
#include "SceneRenderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>

#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#endif

namespace SpaceEngine::Graphics {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr int kVertStrideFloats = 11; // pos(3), normal(3), uv(2), tangent(3)

void PushTriWithTangent(std::vector<float>& v,
                        const Vec3& p0, const Vec3& n0, float u0, float v0,
                        const Vec3& p1, const Vec3& n1, float u1, float v1,
                        const Vec3& p2, const Vec3& n2, float u2, float v2) {
    Vec3 e1 = p1 - p0;
    Vec3 e2 = p2 - p0;
    float du1 = u1 - u0, dv1 = v1 - v0;
    float du2 = u2 - u0, dv2 = v2 - v0;
    float denom = du1 * dv2 - du2 * dv1;
    Vec3 tan{1.0f, 0.0f, 0.0f};
    if (std::fabs(denom) > 1e-6f) {
        float f = 1.0f / denom;
        tan = Vec3{
            f * (dv2 * e1.x - dv1 * e2.x),
            f * (dv2 * e1.y - dv1 * e2.y),
            f * (dv2 * e1.z - dv1 * e2.z)
        }.normalized();
    } else {
        Vec3 ref = (std::fabs(n0.y) < 0.99f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        tan = ref.cross(n0).normalized();
    }

    auto emit = [&](const Vec3& p, const Vec3& n, float u, float uvV) {
        // Gram-Schmidt orthogonalize tangent per vertex
        Vec3 t = (tan - n * n.dot(tan));
        if (t.lengthSq() < 1e-6f) {
            Vec3 ref = (std::fabs(n.y) < 0.99f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            t = ref.cross(n).normalized();
        } else {
            t = t.normalized();
        }
        v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, u, uvV, t.x, t.y, t.z});
    };

    emit(p0, n0, u0, v0);
    emit(p1, n1, u1, v1);
    emit(p2, n2, u2, v2);
}

void BuildCubeMesh(std::vector<float>& v) {
    struct Face { Vec3 a, b, c, d, n; };
    const Face faces[6] = {
        {{-0.5f,-0.5f, 0.5f}, { 0.5f,-0.5f, 0.5f}, { 0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}, { 0, 0, 1}},
        {{ 0.5f,-0.5f,-0.5f}, {-0.5f,-0.5f,-0.5f}, {-0.5f, 0.5f,-0.5f}, { 0.5f, 0.5f,-0.5f}, { 0, 0,-1}},
        {{-0.5f, 0.5f, 0.5f}, { 0.5f, 0.5f, 0.5f}, { 0.5f, 0.5f,-0.5f}, {-0.5f, 0.5f,-0.5f}, { 0, 1, 0}},
        {{-0.5f,-0.5f,-0.5f}, { 0.5f,-0.5f,-0.5f}, { 0.5f,-0.5f, 0.5f}, {-0.5f,-0.5f, 0.5f}, { 0,-1, 0}},
        {{ 0.5f,-0.5f, 0.5f}, { 0.5f,-0.5f,-0.5f}, { 0.5f, 0.5f,-0.5f}, { 0.5f, 0.5f, 0.5f}, { 1, 0, 0}},
        {{-0.5f,-0.5f,-0.5f}, {-0.5f,-0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f,-0.5f}, {-1, 0, 0}},
    };
    for (const auto& f : faces) {
        PushTriWithTangent(v, f.a, f.n, 0.0f, 0.0f, f.b, f.n, 1.0f, 0.0f, f.c, f.n, 1.0f, 1.0f);
        PushTriWithTangent(v, f.c, f.n, 1.0f, 1.0f, f.d, f.n, 0.0f, 1.0f, f.a, f.n, 0.0f, 0.0f);
    }
}

void BuildSphereMesh(std::vector<float>& v, int stacks = 18, int slices = 28) {
    for (int i = 0; i < stacks; ++i) {
        float v0 = static_cast<float>(i) / stacks;
        float v1 = static_cast<float>(i + 1) / stacks;
        float phi0 = kPi * (-0.5f + v0);
        float phi1 = kPi * (-0.5f + v1);
        for (int j = 0; j < slices; ++j) {
            float u0 = static_cast<float>(j) / slices;
            float u1 = static_cast<float>(j + 1) / slices;
            float th0 = 2.0f * kPi * u0;
            float th1 = 2.0f * kPi * u1;

            auto pt = [](float phi, float th) -> Vec3 {
                return {std::cos(phi) * std::cos(th), std::sin(phi), std::cos(phi) * std::sin(th)};
            };
            Vec3 n00 = pt(phi0, th0), n10 = pt(phi0, th1);
            Vec3 n01 = pt(phi1, th0), n11 = pt(phi1, th1);

            PushTriWithTangent(v, n00 * 0.5f, n00, u0, v0, n10 * 0.5f, n10, u1, v0, n11 * 0.5f, n11, u1, v1);
            PushTriWithTangent(v, n11 * 0.5f, n11, u1, v1, n01 * 0.5f, n01, u0, v1, n00 * 0.5f, n00, u0, v0);
        }
    }
}

void BuildCylinderMesh(std::vector<float>& v, int slices = 28) {
    for (int i = 0; i < slices; ++i) {
        float u0 = static_cast<float>(i) / slices;
        float u1 = static_cast<float>(i + 1) / slices;
        float a0 = 2.0f * kPi * u0;
        float a1 = 2.0f * kPi * u1;
        float c0 = std::cos(a0), s0 = std::sin(a0);
        float c1 = std::cos(a1), s1 = std::sin(a1);

        Vec3 b0{c0 * 0.5f, -0.5f, s0 * 0.5f};
        Vec3 b1{c1 * 0.5f, -0.5f, s1 * 0.5f};
        Vec3 t0{c0 * 0.5f,  0.5f, s0 * 0.5f};
        Vec3 t1{c1 * 0.5f,  0.5f, s1 * 0.5f};
        Vec3 n0{c0, 0.0f, s0};
        Vec3 n1{c1, 0.0f, s1};

        PushTriWithTangent(v, b0, n0, u0, 0.0f, b1, n1, u1, 0.0f, t1, n1, u1, 1.0f);
        PushTriWithTangent(v, t1, n1, u1, 1.0f, t0, n0, u0, 1.0f, b0, n0, u0, 0.0f);

        Vec3 up{0, 1, 0};
        Vec3 dn{0, -1, 0};
        PushTriWithTangent(v, {0, 0.5f, 0}, up, 0.5f, 0.5f, t1, up, 0.5f + c1 * 0.5f, 0.5f + s1 * 0.5f, t0, up, 0.5f + c0 * 0.5f, 0.5f + s0 * 0.5f);
        PushTriWithTangent(v, {0, -0.5f, 0}, dn, 0.5f, 0.5f, b0, dn, 0.5f + c0 * 0.5f, 0.5f + s0 * 0.5f, b1, dn, 0.5f + c1 * 0.5f, 0.5f + s1 * 0.5f);
    }
}

void BuildWedgeMesh(std::vector<float>& v) {
    Vec3 a{-0.5f,-0.5f, 0.5f}, b{ 0.5f,-0.5f, 0.5f}, c{ 0.5f,-0.5f,-0.5f}, d{-0.5f,-0.5f,-0.5f};
    Vec3 e{-0.5f, 0.5f,-0.5f}, f{ 0.5f, 0.5f,-0.5f};
    Vec3 nDown{0,-1,0}, nBack{0,0,-1}, nLeft{-1,0,0}, nRight{1,0,0};
    Vec3 nSlope = Vec3{0.0f, 1.0f, 1.0f}.normalized();

    PushTriWithTangent(v, d, nDown, 0, 0, c, nDown, 1, 0, b, nDown, 1, 1);
    PushTriWithTangent(v, b, nDown, 1, 1, a, nDown, 0, 1, d, nDown, 0, 0);
    PushTriWithTangent(v, c, nBack, 0, 0, d, nBack, 1, 0, e, nBack, 1, 1);
    PushTriWithTangent(v, e, nBack, 1, 1, f, nBack, 0, 1, c, nBack, 0, 0);
    PushTriWithTangent(v, a, nSlope, 0, 0, b, nSlope, 1, 0, f, nSlope, 1, 1);
    PushTriWithTangent(v, f, nSlope, 1, 1, e, nSlope, 0, 1, a, nSlope, 0, 0);
    PushTriWithTangent(v, d, nLeft, 0, 0, a, nLeft, 1, 0, e, nLeft, 0, 1);
    PushTriWithTangent(v, b, nRight, 0, 0, c, nRight, 1, 0, f, nRight, 1, 1);
}

void UploadMesh(const std::vector<float>& verts, GLuint& vao, GLuint& vbo, GLsizei& count) {
    auto& gl = GetGL();
    gl.GenVertexArrays(1, &vao);
    gl.GenBuffers(1, &vbo);
    gl.BindVertexArray(vao);
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<ptrdiff_gl>(verts.size() * sizeof(float)), verts.data(), GL_STATIC_DRAW);

    const GLsizei stride = kVertStrideFloats * static_cast<GLsizei>(sizeof(float));
    gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    gl.EnableVertexAttribArray(1);
    gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    gl.EnableVertexAttribArray(2);
    gl.VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(8 * sizeof(float)));
    gl.EnableVertexAttribArray(3);

    gl.BindVertexArray(0);
    count = static_cast<GLsizei>(verts.size() / kVertStrideFloats);
}

Mat4 InvertMat4(const Mat4& mat) {
    const float* m = mat.m.data();
    float inv[16]{};

    inv[0] = m[5]  * m[10] * m[15] - m[5]  * m[11] * m[14] - m[9]  * m[6]  * m[15] +
             m[9]  * m[7]  * m[14] + m[13] * m[6]  * m[11] - m[13] * m[7]  * m[10];
    inv[4] = -m[4]  * m[10] * m[15] + m[4]  * m[11] * m[14] + m[8]  * m[6]  * m[15] -
              m[8]  * m[7]  * m[14] - m[12] * m[6]  * m[11] + m[12] * m[7]  * m[10];
    inv[8] = m[4]  * m[9] * m[15] - m[4]  * m[11] * m[13] - m[8]  * m[5] * m[15] +
             m[8]  * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4]  * m[9] * m[14] + m[4]  * m[10] * m[13] + m[8]  * m[5] * m[14] -
               m[8]  * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1]  * m[10] * m[15] + m[1]  * m[11] * m[14] + m[9]  * m[2] * m[15] -
              m[9]  * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0]  * m[10] * m[15] - m[0]  * m[11] * m[14] - m[8]  * m[2] * m[15] +
             m[8]  * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0]  * m[9] * m[15] + m[0]  * m[11] * m[13] + m[8]  * m[1] * m[15] -
              m[8]  * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0]  * m[9] * m[14] - m[0]  * m[10] * m[13] - m[8]  * m[1] * m[14] +
              m[8]  * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1]  * m[6] * m[15] - m[1]  * m[7] * m[14] - m[5]  * m[2] * m[15] +
             m[5]  * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0]  * m[6] * m[15] + m[0]  * m[7] * m[14] + m[4]  * m[2] * m[15] -
              m[4]  * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0]  * m[5] * m[15] - m[0]  * m[7] * m[13] - m[4]  * m[1] * m[15] +
              m[4]  * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0]  * m[5] * m[14] + m[0]  * m[6] * m[13] + m[4]  * m[1] * m[14] -
               m[4]  * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
              m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
               m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::fabs(det) < 1e-8f) {
        return Mat4::identity();
    }
    det = 1.0f / det;
    Mat4 out{};
    for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * det;
    return out;
}

bool LoadSimpleRGBImage(const std::string& path, int& outW, int& outH, std::vector<std::uint8_t>& outRgb) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (data.size() < 18) return false;

    // 1. Uncompressed 24/32-bit BMP
    if (data[0] == 'B' && data[1] == 'M' && data.size() >= 54) {
        std::uint32_t dataOff = *reinterpret_cast<const std::uint32_t*>(&data[10]);
        std::int32_t w = *reinterpret_cast<const std::int32_t*>(&data[18]);
        std::int32_t h = *reinterpret_cast<const std::int32_t*>(&data[22]);
        std::uint16_t bpp = *reinterpret_cast<const std::uint16_t*>(&data[28]);
        std::uint32_t comp = *reinterpret_cast<const std::uint32_t*>(&data[30]);
        if (comp == 0 && (bpp == 24 || bpp == 32) && w > 0 && std::abs(h) > 0 && w <= 4096 && std::abs(h) <= 4096) {
            const int absH = std::abs(h);
            const bool topDown = (h < 0);
            const std::size_t rowStride = ((static_cast<std::size_t>(w) * (bpp / 8)) + 3u) & ~3u;
            if (dataOff + rowStride * absH <= data.size()) {
                outW = w;
                outH = absH;
                outRgb.resize(static_cast<std::size_t>(w) * absH * 3);
                for (int y = 0; y < absH; ++y) {
                    const int srcY = topDown ? y : (absH - 1 - y);
                    const std::uint8_t* srcRow = &data[dataOff + srcY * rowStride];
                    std::uint8_t* dstRow = &outRgb[static_cast<std::size_t>(y) * w * 3];
                    for (int x = 0; x < w; ++x) {
                        const std::uint8_t* px = srcRow + x * (bpp / 8);
                        dstRow[x * 3 + 0] = px[2];
                        dstRow[x * 3 + 1] = px[1];
                        dstRow[x * 3 + 2] = px[0];
                    }
                }
                return true;
            }
        }
    }

    // 2. Binary PPM (P6)
    if (data[0] == 'P' && data[1] == '6') {
        std::size_t pos = 2;
        auto readToken = [&]() -> std::string {
            while (pos < data.size()) {
                if (data[pos] == '#') {
                    while (pos < data.size() && data[pos] != '\n') ++pos;
                } else if (data[pos] <= ' ') {
                    ++pos;
                } else {
                    break;
                }
            }
            std::string tok;
            while (pos < data.size() && data[pos] > ' ') {
                tok.push_back(static_cast<char>(data[pos++]));
            }
            return tok;
        };
        int w = std::atoi(readToken().c_str());
        int h = std::atoi(readToken().c_str());
        int maxv = std::atoi(readToken().c_str());
        if (pos < data.size()) ++pos; // single whitespace
        if (w > 0 && h > 0 && maxv == 255 && pos + static_cast<std::size_t>(w) * h * 3 <= data.size()) {
            outW = w;
            outH = h;
            outRgb.assign(data.begin() + static_cast<std::ptrdiff_t>(pos),
                          data.begin() + static_cast<std::ptrdiff_t>(pos + static_cast<std::size_t>(w) * h * 3));
            return true;
        }
    }

    return false;
}

int ShapeToMeshType(const std::string& shape) {
    if (shape == "Sphere") return 1;
    if (shape == "Cylinder") return 2;
    if (shape == "Wedge") return 3;
    return 0; // Cube
}

// ======================= Shaders =======================

const char* kPbrVertSrc = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec3 aTangent;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpace0;
uniform mat4 uLightSpace1;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
out mat3 vTBN;
out float vViewDepth;
out vec4 vLightSpacePos0;
out vec4 vLightSpacePos1;

void main() {
    vec4 worldPos = uModel * vec4(aPos, 1.0);
    vWorldPos = worldPos.xyz;
    mat3 normalMat = mat3(transpose(inverse(uModel)));
    vec3 N = normalize(normalMat * aNormal);
    vec3 T = normalize(normalMat * aTangent);
    T = normalize(T - dot(T, N) * N);
    vec3 B = cross(N, T);
    vNormal = N;
    vTBN = mat3(T, B, N);
    vUV = aUV;

    vec4 viewPos = uView * worldPos;
    vViewDepth = -viewPos.z;
    vLightSpacePos0 = uLightSpace0 * worldPos;
    vLightSpacePos1 = uLightSpace1 * worldPos;
    gl_Position = uProjection * viewPos;
}
)";

const char* kPbrFragSrc = R"(#version 330 core
out vec4 FragColor;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in mat3 vTBN;
in float vViewDepth;
in vec4 vLightSpacePos0;
in vec4 vLightSpacePos1;

uniform vec3  uObjectColor;
uniform float uRoughness;
uniform float uMetallic;
uniform float uAO;
uniform vec3  uEmissiveColor;
uniform float uEmissiveStrength;
uniform float uNormalStrength;
uniform int   uUseNormalMap;
uniform sampler2D uNormalMap;
uniform int   uIsBaseplate;
uniform int   uIsSelected;

uniform vec3  uLightDir;
uniform vec3  uLightColor;
uniform vec3  uViewPos;
uniform float uClockTime;
uniform int   uShadowQuality;
uniform int   uUseSecondCascade;
uniform float uCascadeSplit;
uniform sampler2D uShadowMap0;
uniform sampler2D uShadowMap1;
uniform mat4  uLightSpace0;
uniform mat4  uLightSpace1;

uniform int   uLightCount;
uniform vec4  uLightPosType[16];
uniform vec4  uLightDirRange[16];
uniform vec4  uLightColorInt[16];
uniform vec4  uLightCone[16];

const float PI = 3.14159265359;

const vec2 kPoissonDisk[9] = vec2[](
    vec2(-0.7071,  0.7071), vec2( 0.0000,  0.9500), vec2( 0.7071,  0.7071),
    vec2(-0.9500,  0.0000), vec2( 0.0000,  0.0000), vec2( 0.9500,  0.0000),
    vec2(-0.7071, -0.7071), vec2( 0.0000, -0.9500), vec2( 0.7071, -0.7071)
);

float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;
    float denom = (NdotH2 * (a2 - 1.0) + 1.0);
    return a2 / max(PI * denom * denom, 0.0001);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    return GeometrySchlickGGX(NdotV, roughness) * GeometrySchlickGGX(NdotL, roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 FresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// Analytical Physical Sky + IBL (matches skybox gradient & sun)
void EvalSkyPalette(float clockTime, out vec3 zenith, out vec3 horizon, out vec3 ground, out vec3 sunGlow) {
    float dayFactor = clamp(sin((clockTime - 6.0) / 12.0 * PI), 0.0, 1.0);
    float sunsetFactor = clamp(1.0 - abs(dayFactor - 0.18) * 4.0, 0.0, 1.0);
    zenith  = mix(vec3(0.02, 0.03, 0.07), vec3(0.14, 0.34, 0.72), dayFactor);
    horizon = mix(vec3(0.06, 0.07, 0.12), vec3(0.58, 0.70, 0.86), dayFactor);
    horizon = mix(horizon, vec3(0.95, 0.45, 0.18), sunsetFactor * 0.65);
    ground  = mix(vec3(0.02, 0.02, 0.025), vec3(0.11, 0.115, 0.125), dayFactor);
    sunGlow = mix(vec3(0.25, 0.30, 0.50), vec3(1.80, 1.55, 1.20), dayFactor);
    sunGlow = mix(sunGlow, vec3(2.20, 0.90, 0.35), sunsetFactor * 0.65);
}

vec3 EvalSkyIrradiance(vec3 N, float clockTime) {
    vec3 zenith, horizon, ground, sunGlow;
    EvalSkyPalette(clockTime, zenith, horizon, ground, sunGlow);
    float up = N.y;
    vec3 skyCol = mix(horizon, zenith, clamp(up, 0.0, 1.0));
    vec3 col = mix(ground, skyCol, smoothstep(-0.25, 0.45, up));
    return col * 0.95;
}

vec3 EvalSkySpecularIBL(vec3 R, float roughness, vec3 sunDir, float clockTime) {
    vec3 zenith, horizon, ground, sunGlow;
    EvalSkyPalette(clockTime, zenith, horizon, ground, sunGlow);
    float up = R.y;
    vec3 sharpSky = mix(horizon, zenith, pow(clamp(up, 0.0, 1.0), 0.6));
    vec3 sharpEnv = mix(ground, sharpSky, smoothstep(-0.08, 0.12, up));

    // Sun specular disc reflection (broadens cleanly with roughness)
    float sunDot = max(dot(R, sunDir), 0.0);
    float specExp = mix(180.0, 6.0, roughness * roughness);
    float sunSpec = pow(sunDot, specExp) * mix(1.4, 0.18, roughness);
    sharpEnv += sunGlow * sunSpec;

    // Blend toward diffuse sky irradiance as roughness approaches 1
    vec3 roughEnv = EvalSkyIrradiance(R, clockTime);
    return mix(sharpEnv, roughEnv, roughness * roughness);
}

// Split-sum BRDF LUT approximation (Karis / Unreal Engine)
vec3 EnvBRDFApprox(vec3 F0, float roughness, float NdotV) {
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4( 1.0,  0.0425,  1.040, -0.040);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    vec2 AB = vec2(-1.04, 1.04) * a004 + r.zw;
    return F0 * AB.x + AB.y;
}

float SampleShadowCascade(sampler2D smap, mat4 lightSpace, vec3 worldPos, vec3 N, vec3 L, float normalOffsetScale) {
    float NdotL = max(dot(N, L), 0.0);
    // Normal-offset bias prevents shadow acne on sloped surfaces without peter-panning
    vec3 offsetWorld = worldPos + N * (normalOffsetScale * (1.0 - NdotL * 0.65));
    vec4 lsPos = lightSpace * vec4(offsetWorld, 1.0);
    vec3 proj = lsPos.xyz / lsPos.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) {
        return 0.0;
    }

    vec2 texelSize = 1.0 / vec2(textureSize(smap, 0));
    float bias = max(0.0006 * (1.0 - NdotL), 0.00025);
    float shadow = 0.0;

    if (uShadowQuality == 1) {
        for (int x = -1; x <= 1; ++x) {
            for (int y = -1; y <= 1; ++y) {
                float pcfDepth = texture(smap, proj.xy + vec2(x, y) * texelSize).r;
                shadow += (proj.z - bias > pcfDepth) ? 1.0 : 0.0;
            }
        }
        return shadow / 9.0;
    }

    // High quality: rotated 9-tap Poisson disk PCF
    float angle = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
    float s = sin(angle);
    float c = cos(angle);
    mat2 rot = mat2(c, -s, s, c);
    float spread = 1.65;
    for (int i = 0; i < 9; ++i) {
        vec2 offset = (rot * kPoissonDisk[i]) * texelSize * spread;
        float pcfDepth = texture(smap, proj.xy + offset).r;
        shadow += (proj.z - bias > pcfDepth) ? 1.0 : 0.0;
    }
    return shadow / 9.0;
}

float ComputeShadow(vec3 worldPos, vec3 N, vec3 L) {
    if (uShadowQuality <= 0) return 0.0;
    if (uUseSecondCascade == 0) {
        return SampleShadowCascade(uShadowMap0, uLightSpace0, worldPos, N, L, 0.06);
    }
    if (vViewDepth < uCascadeSplit) {
        float s0 = SampleShadowCascade(uShadowMap0, uLightSpace0, worldPos, N, L, 0.035);
        float blendStart = uCascadeSplit * 0.85;
        if (vViewDepth > blendStart) {
            float s1 = SampleShadowCascade(uShadowMap1, uLightSpace1, worldPos, N, L, 0.14);
            float t = clamp((vViewDepth - blendStart) / max(uCascadeSplit - blendStart, 0.001), 0.0, 1.0);
            return mix(s0, s1, t);
        }
        return s0;
    }
    return SampleShadowCascade(uShadowMap1, uLightSpace1, worldPos, N, L, 0.14);
}

vec3 EvalCookTorrance(vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 albedo, float roughness, float metallic, vec3 F0) {
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) return vec3(0.0);
    vec3 H = normalize(V + L);
    float NDF = DistributionGGX(N, H, roughness);
    float G   = GeometrySmith(N, V, L, roughness);
    vec3  F   = FresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 numerator = NDF * G * F;
    float denom = 4.0 * max(dot(N, V), 0.001) * NdotL + 0.0001;
    vec3 specular = numerator / denom;

    vec3 kS = F;
    vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);
    return (kD * albedo / PI + specular) * radiance * NdotL;
}

void main() {
    // Convert sRGB albedo to linear
    vec3 albedo = pow(max(uObjectColor, vec3(0.0)), vec3(2.2));
    float rough = clamp(uRoughness, 0.04, 1.0);
    float metal = clamp(uMetallic, 0.0, 1.0);

    if (uIsBaseplate == 1) {
        vec2 g1 = abs(fract(vWorldPos.xz * 0.5 - 0.5) - 0.5) / max(fwidth(vWorldPos.xz * 0.5), vec2(0.0005));
        float minorLine = 1.0 - min(min(g1.x, g1.y), 1.0);
        vec2 g5 = abs(fract(vWorldPos.xz * 0.1 - 0.5) - 0.5) / max(fwidth(vWorldPos.xz * 0.1), vec2(0.0005));
        float majorLine = 1.0 - min(min(g5.x, g5.y), 1.0);
        float distFade = 1.0 - smoothstep(28.0, 115.0, length(vWorldPos.xz - uViewPos.xz));
        albedo = mix(albedo, albedo * 1.38, minorLine * 0.25 * distFade);
        albedo = mix(albedo, albedo * 1.85, majorLine * 0.55 * distFade);
    }

    vec3 N = normalize(vNormal);
    if (uUseNormalMap == 1 && uNormalStrength > 0.001) {
        vec3 tn = texture(uNormalMap, vUV).xyz * 2.0 - 1.0;
        tn.xy *= uNormalStrength;
        tn = normalize(tn);
        N = normalize(vTBN * tn);
    }

    vec3 V = normalize(uViewPos - vWorldPos);
    float NdotV = max(dot(N, V), 0.001);
    vec3 F0 = mix(vec3(0.04), albedo, metal);

    // 1. Directional Sun Light + 2-Cascade Shadow
    vec3 sunL = normalize(-uLightDir);
    float shadow = ComputeShadow(vWorldPos, N, sunL);
    vec3 Lo = EvalCookTorrance(N, V, sunL, uLightColor, albedo, rough, metal, F0) * (1.0 - shadow);

    // 2. Dynamic Point / Spot / Directional Lights
    int count = min(uLightCount, 16);
    for (int i = 0; i < count; ++i) {
        int lType = int(uLightPosType[i].w + 0.5);
        vec3 lPos = uLightPosType[i].xyz;
        vec3 lDir = normalize(uLightDirRange[i].xyz);
        float lRange = max(uLightDirRange[i].w, 0.1);
        vec3 lColor = uLightColorInt[i].rgb * uLightColorInt[i].w;

        vec3 L;
        float attenuation = 1.0;
        if (lType == 0) {
            L = -lDir;
        } else {
            vec3 toLight = lPos - vWorldPos;
            float dist = length(toLight);
            if (dist >= lRange) continue;
            L = toLight / max(dist, 0.0001);
            float ratio = dist / lRange;
            float window = clamp(1.0 - ratio * ratio * ratio * ratio, 0.0, 1.0);
            attenuation = (window * window) / (dist * dist + 1.0);

            if (lType == 2) {
                float theta = dot(-L, lDir);
                float cosInner = uLightCone[i].x;
                float cosOuter = uLightCone[i].y;
                float spot = clamp((theta - cosOuter) / max(cosInner - cosOuter, 0.001), 0.0, 1.0);
                attenuation *= spot * spot;
            }
        }
        Lo += EvalCookTorrance(N, V, L, lColor * attenuation, albedo, rough, metal, F0);
    }

    // 3. Procedural Physical Sky IBL (Diffuse Irradiance + Prefiltered Specular + Split-Sum BRDF)
    vec3 kS = FresnelSchlickRoughness(NdotV, F0, rough);
    vec3 kD = (1.0 - kS) * (1.0 - metal);
    vec3 irradiance = EvalSkyIrradiance(N, uClockTime);
    vec3 diffuseIBL = irradiance * albedo;

    vec3 R = reflect(-V, N);
    vec3 prefilteredColor = EvalSkySpecularIBL(R, rough, sunL, uClockTime);
    vec3 specularIBL = prefilteredColor * EnvBRDFApprox(F0, rough, NdotV);

    vec3 ambient = (kD * diffuseIBL + specularIBL) * clamp(uAO, 0.0, 1.0);

    // 4. Emissive (HDR — triggers Bloom when > threshold)
    vec3 emissive = pow(max(uEmissiveColor, vec3(0.0)), vec3(2.2)) * max(uEmissiveStrength, 0.0);

    vec3 color = ambient + Lo + emissive;

    // Selection subtle Fresnel rim
    if (uIsSelected == 1) {
        float rim = pow(1.0 - NdotV, 2.5);
        color += vec3(0.45, 0.50, 0.58) * rim;
    }

    // Distance atmospheric perspective fog (subtle, preserves HDR)
    float dist = length(vWorldPos - uViewPos);
    float fogFactor = clamp((dist - 90.0) / 280.0, 0.0, 0.65);
    vec3 zenith, horizon, ground, sunGlow;
    EvalSkyPalette(uClockTime, zenith, horizon, ground, sunGlow);
    color = mix(color, horizon * 0.75, fogFactor);

    FragColor = vec4(color, 1.0);
}
)";

const char* kSkyboxVertSrc = R"(#version 330 core
layout(location = 0) in vec2 aPos;
out vec2 vNdc;
void main() {
    vNdc = aPos;
    gl_Position = vec4(aPos, 0.9999, 1.0);
}
)";

const char* kSkyboxFragSrc = R"(#version 330 core
in vec2 vNdc;
out vec4 FragColor;

uniform mat4  uInvViewProj;
uniform vec3  uSunDir;
uniform float uClockTime;
uniform int   uIs2D;

const float PI = 3.14159265359;

void main() {
    if (uIs2D == 1) {
        FragColor = vec4(0.015, 0.015, 0.017, 1.0);
        return;
    }

    vec4 nearP = uInvViewProj * vec4(vNdc, -1.0, 1.0);
    vec4 farP  = uInvViewProj * vec4(vNdc,  1.0, 1.0);
    vec3 rayDir = normalize(farP.xyz / farP.w - nearP.xyz / nearP.w);

    float dayFactor = clamp(sin((uClockTime - 6.0) / 12.0 * PI), 0.0, 1.0);
    float sunsetFactor = clamp(1.0 - abs(dayFactor - 0.18) * 4.0, 0.0, 1.0);

    vec3 zenith  = mix(vec3(0.015, 0.022, 0.055), vec3(0.11, 0.28, 0.66), dayFactor);
    vec3 horizon = mix(vec3(0.045, 0.055, 0.095), vec3(0.54, 0.67, 0.84), dayFactor);
    horizon = mix(horizon, vec3(0.95, 0.44, 0.16), sunsetFactor * 0.65);
    vec3 ground  = mix(vec3(0.015, 0.016, 0.02), vec3(0.09, 0.095, 0.105), dayFactor);

    float up = rayDir.y;
    vec3 sky = mix(horizon, zenith, pow(clamp(up, 0.0, 1.0), 0.55));
    vec3 col = mix(ground, sky, smoothstep(-0.06, 0.06, up));

    // Mie sun halo + HDR solar disc
    vec3 sunL = normalize(-uSunDir);
    float sunDot = max(dot(rayDir, sunL), 0.0);
    vec3 sunTint = mix(vec3(1.0, 0.90, 0.72), vec3(1.0, 0.52, 0.22), sunsetFactor);
    float halo = pow(sunDot, 16.0) * 0.35 + pow(sunDot, 180.0) * 1.4;
    float disc = smoothstep(0.9992, 0.9997, sunDot) * 5.0;
    col += sunTint * (halo + disc) * (0.15 + 0.85 * dayFactor) * smoothstep(-0.04, 0.05, up);

    FragColor = vec4(col, 1.0);
}
)";

const char* kGrid2DVertSrc = R"(#version 330 core
layout(location = 0) in vec2 aPos;
uniform mat4 uViewProj;
out vec2 vWorldXY;
void main() {
    vWorldXY = aPos * 200.0;
    gl_Position = uViewProj * vec4(vWorldXY, -0.05, 1.0);
}
)";

const char* kGrid2DFragSrc = R"(#version 330 core
in vec2 vWorldXY;
out vec4 FragColor;
uniform float uGridStep;
void main() {
    float stepVal = max(uGridStep, 0.25);
    vec2 coord = vWorldXY / stepVal;
    vec2 g = abs(fract(coord - 0.5) - 0.5) / max(fwidth(coord), vec2(0.0005));
    float minorLine = 1.0 - min(min(g.x, g.y), 1.0);
    vec2 majorCoord = vWorldXY / (stepVal * 5.0);
    vec2 gM = abs(fract(majorCoord - 0.5) - 0.5) / max(fwidth(majorCoord), vec2(0.0005));
    float majorLine = 1.0 - min(min(gM.x, gM.y), 1.0);
    float axisX = 1.0 - smoothstep(0.0, 0.05, abs(vWorldXY.y));
    float axisY = 1.0 - smoothstep(0.0, 0.05, abs(vWorldXY.x));
    vec3 col = vec3(0.015, 0.015, 0.017);
    col = mix(col, vec3(0.05, 0.05, 0.055), minorLine * 0.8);
    col = mix(col, vec3(0.11, 0.11, 0.12), majorLine * 0.9);
    col = mix(col, vec3(0.42, 0.15, 0.15), axisX * 0.85);
    col = mix(col, vec3(0.15, 0.36, 0.22), axisY * 0.85);
    FragColor = vec4(col, 1.0);
}
)";

const char* kFullscreenVertSrc = R"(#version 330 core
layout(location = 0) in vec2 aPos;
out vec2 vUV;
void main() {
    vUV = aPos * 0.5 + 0.5;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

const char* kSsaoFragSrc = R"(#version 330 core
in vec2 vUV;
out float FragAO;

uniform sampler2D uDepthTex;
uniform mat4 uProj;
uniform mat4 uInvProj;
uniform vec2 uTexelSize;
uniform int  uSampleCount;

const vec3 kKernel[12] = vec3[](
    vec3( 0.04,  0.04, 0.08), vec3(-0.12,  0.08, 0.15), vec3( 0.18, -0.10, 0.22),
    vec3(-0.08, -0.22, 0.28), vec3( 0.30,  0.16, 0.34), vec3(-0.34,  0.20, 0.40),
    vec3( 0.22, -0.36, 0.46), vec3(-0.42, -0.18, 0.52), vec3( 0.48,  0.32, 0.58),
    vec3(-0.26,  0.52, 0.64), vec3( 0.56, -0.34, 0.72), vec3(-0.50, -0.46, 0.82)
);

vec3 ReconstructViewPos(vec2 uv, float depth) {
    vec4 ndc = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 viewP = uInvProj * ndc;
    return viewP.xyz / max(viewP.w, 0.0001);
}

void main() {
    float depth = texture(uDepthTex, vUV).r;
    if (depth >= 0.9995) {
        FragAO = 1.0;
        return;
    }

    vec3 P = ReconstructViewPos(vUV, depth);
    // Reconstruct view-space normal from depth derivatives (fast, zero extra G-buffer needed)
    vec3 dPx = ReconstructViewPos(vUV + vec2(uTexelSize.x, 0.0), texture(uDepthTex, vUV + vec2(uTexelSize.x, 0.0)).r) - P;
    vec3 dPy = ReconstructViewPos(vUV + vec2(0.0, uTexelSize.y), texture(uDepthTex, vUV + vec2(0.0, uTexelSize.y)).r) - P;
    vec3 N = normalize(cross(dPx, dPy));
    if (N.z < 0.0) N = -N;

    float angle = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
    vec3 randVec = vec3(cos(angle), sin(angle), 0.0);
    vec3 T = normalize(randVec - N * dot(randVec, N));
    vec3 B = cross(N, T);
    mat3 TBN = mat3(T, B, N);

    float radius = 0.85;
    float bias = 0.035;
    float occlusion = 0.0;
    int count = clamp(uSampleCount, 4, 12);

    for (int i = 0; i < count; ++i) {
        vec3 samplePos = P + (TBN * kKernel[i]) * radius;
        vec4 offset = uProj * vec4(samplePos, 1.0);
        vec2 suv = (offset.xy / max(offset.w, 0.0001)) * 0.5 + 0.5;
        if (suv.x < 0.0 || suv.x > 1.0 || suv.y < 0.0 || suv.y > 1.0) continue;
        float sampleDepth = texture(uDepthTex, suv).r;
        if (sampleDepth >= 0.9995) continue;
        vec3 occPos = ReconstructViewPos(suv, sampleDepth);
        float rangeCheck = smoothstep(0.0, 1.0, radius / max(abs(P.z - occPos.z), 0.0001));
        occlusion += ((occPos.z >= samplePos.z + bias) ? 1.0 : 0.0) * rangeCheck;
    }

    FragAO = clamp(1.0 - (occlusion / float(count)), 0.15, 1.0);
}
)";

const char* kSsaoBlurFragSrc = R"(#version 330 core
in vec2 vUV;
out float FragAO;
uniform sampler2D uInputTex;
uniform vec2 uDirection;
void main() {
    float sum = texture(uInputTex, vUV).r * 0.28;
    sum += texture(uInputTex, vUV + uDirection * 1.0).r * 0.22;
    sum += texture(uInputTex, vUV - uDirection * 1.0).r * 0.22;
    sum += texture(uInputTex, vUV + uDirection * 2.0).r * 0.14;
    sum += texture(uInputTex, vUV - uDirection * 2.0).r * 0.14;
    FragAO = sum;
}
)";

const char* kBloomBrightFragSrc = R"(#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uHdrTex;
uniform float uThreshold;
void main() {
    vec3 c = texture(uHdrTex, vUV).rgb;
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float knee = 0.25;
    float soft = clamp(lum - uThreshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / max(4.0 * knee, 0.0001);
    float contrib = max(soft, lum - uThreshold) / max(lum, 0.0001);
    FragColor = vec4(c * max(contrib, 0.0), 1.0);
}
)";

const char* kBloomBlurFragSrc = R"(#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uInputTex;
uniform vec2 uDirection;
const float kWeights[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
void main() {
    vec3 result = texture(uInputTex, vUV).rgb * kWeights[0];
    for (int i = 1; i < 5; ++i) {
        vec2 off = uDirection * float(i);
        result += texture(uInputTex, vUV + off).rgb * kWeights[i];
        result += texture(uInputTex, vUV - off).rgb * kWeights[i];
    }
    FragColor = vec4(result, 1.0);
}
)";

const char* kPostCompositeFragSrc = R"(#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uHdrTex;
uniform sampler2D uBloomTex;
uniform sampler2D uSsaoTex;
uniform int   uAcesEnabled;
uniform int   uBloomEnabled;
uniform float uBloomIntensity;
uniform int   uSsaoEnabled;
uniform float uSsaoStrength;
uniform float uExposure;

vec3 ACESFilm(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 hdr = texture(uHdrTex, vUV).rgb;
    if (uSsaoEnabled == 1) {
        float ao = texture(uSsaoTex, vUV).r;
        hdr *= mix(1.0, ao, clamp(uSsaoStrength, 0.0, 1.0));
    }
    if (uBloomEnabled == 1) {
        vec3 bloom = texture(uBloomTex, vUV).rgb;
        hdr += bloom * max(uBloomIntensity, 0.0);
    }

    hdr *= max(uExposure, 0.1);
    vec3 mapped = (uAcesEnabled == 1) ? ACESFilm(hdr) : clamp(hdr, 0.0, 1.0);
    mapped = pow(mapped, vec3(1.0 / 2.2));
    FragColor = vec4(mapped, 1.0);
}
)";

} // namespace

// ======================= SceneRenderer Implementation =======================

SceneRenderer::~SceneRenderer() {
    ShutdownGPU();
}

bool SceneRenderer::IsImGuiDebugCompiled() {
#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    return true;
#else
    return false;
#endif
}

GLuint SceneRenderer::CreateDefaultFlatNormalTexture() {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    const std::uint8_t flatNormal[4] = { 128, 128, 255, 255 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, flatNormal);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return tex;
}

GLuint SceneRenderer::CreateProceduralNormalTexture(const std::string& kind) {
    constexpr int S = 128;
    std::vector<float> h(S * S, 0.0f);
    auto hash2 = [](int x, int y) -> float {
        int n = x * 374761393 + y * 668265263;
        n = (n ^ (n >> 13)) * 1274126177;
        return static_cast<float>((n ^ (n >> 16)) & 0xFFFF) / 65535.0f;
    };

    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            float val = 0.0f;
            if (kind == "procedural:metal") {
                // Fine brushed horizontal grain
                float row = hash2(0, y) * 0.6f + hash2(x / 8, y) * 0.4f;
                val = row * 0.45f;
            } else if (kind == "procedural:grid") {
                int gx = x % 32;
                int gy = y % 32;
                val = (gx < 2 || gy < 2) ? 0.0f : 1.0f;
            } else {
                // procedural:stone — multi-octave rocky bumps
                float n1 = hash2(x / 4, y / 4);
                float n2 = hash2(x / 2, y / 2);
                float n3 = hash2(x, y);
                val = n1 * 0.55f + n2 * 0.30f + n3 * 0.15f;
            }
            h[y * S + x] = val;
        }
    }

    std::vector<std::uint8_t> rgb(S * S * 3);
    const float strength = (kind == "procedural:metal") ? 1.4f : 2.6f;
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            int xm = (x + S - 1) % S, xp = (x + 1) % S;
            int ym = (y + S - 1) % S, yp = (y + 1) % S;
            float dx = (h[y * S + xp] - h[y * S + xm]) * strength;
            float dy = (h[yp * S + x] - h[ym * S + x]) * strength;
            Vec3 n = Vec3{-dx, -dy, 1.0f}.normalized();
            rgb[(y * S + x) * 3 + 0] = static_cast<std::uint8_t>(std::clamp((n.x * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            rgb[(y * S + x) * 3 + 1] = static_cast<std::uint8_t>(std::clamp((n.y * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            rgb[(y * S + x) * 3 + 2] = static_cast<std::uint8_t>(std::clamp((n.z * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
        }
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, S, S, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    auto& gl = GetGL();
    if (gl.GenerateMipmap) gl.GenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return tex;
}

GLuint SceneRenderer::GetOrLoadNormalMap(const std::string& path) {
    if (path.empty()) return m_DefaultFlatNormalTex;
    auto it = m_NormalMapCache.find(path);
    if (it != m_NormalMapCache.end()) return it->second;

    GLuint tex = 0;
    if (path.rfind("procedural:", 0) == 0) {
        tex = CreateProceduralNormalTexture(path);
    } else {
        int w = 0, h = 0;
        std::vector<std::uint8_t> rgb;
        if (LoadSimpleRGBImage(path, w, h, rgb)) {
            glGenTextures(1, &tex);
            glBindTexture(GL_TEXTURE_2D, tex);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
            auto& gl = GetGL();
            if (gl.GenerateMipmap) gl.GenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        } else {
            tex = m_DefaultFlatNormalTex;
        }
    }
    m_NormalMapCache[path] = tex;
    return tex;
}

void SceneRenderer::CacheAllUniformLocations() {
    auto& gl = GetGL();
    m_LitLoc.view              = gl.GetUniformLocation(m_LitSceneProgram, "uView");
    m_LitLoc.projection        = gl.GetUniformLocation(m_LitSceneProgram, "uProjection");
    m_LitLoc.lightSpace0       = gl.GetUniformLocation(m_LitSceneProgram, "uLightSpace0");
    m_LitLoc.lightSpace1       = gl.GetUniformLocation(m_LitSceneProgram, "uLightSpace1");
    m_LitLoc.cascadeSplit      = gl.GetUniformLocation(m_LitSceneProgram, "uCascadeSplit");
    m_LitLoc.useSecondCascade  = gl.GetUniformLocation(m_LitSceneProgram, "uUseSecondCascade");
    m_LitLoc.model             = gl.GetUniformLocation(m_LitSceneProgram, "uModel");
    m_LitLoc.objectColor       = gl.GetUniformLocation(m_LitSceneProgram, "uObjectColor");
    m_LitLoc.roughness         = gl.GetUniformLocation(m_LitSceneProgram, "uRoughness");
    m_LitLoc.metallic          = gl.GetUniformLocation(m_LitSceneProgram, "uMetallic");
    m_LitLoc.ao                = gl.GetUniformLocation(m_LitSceneProgram, "uAO");
    m_LitLoc.emissiveColor     = gl.GetUniformLocation(m_LitSceneProgram, "uEmissiveColor");
    m_LitLoc.emissiveStrength  = gl.GetUniformLocation(m_LitSceneProgram, "uEmissiveStrength");
    m_LitLoc.normalStrength    = gl.GetUniformLocation(m_LitSceneProgram, "uNormalStrength");
    m_LitLoc.useNormalMap      = gl.GetUniformLocation(m_LitSceneProgram, "uUseNormalMap");
    m_LitLoc.normalMap         = gl.GetUniformLocation(m_LitSceneProgram, "uNormalMap");
    m_LitLoc.isBaseplate       = gl.GetUniformLocation(m_LitSceneProgram, "uIsBaseplate");
    m_LitLoc.isSelected        = gl.GetUniformLocation(m_LitSceneProgram, "uIsSelected");
    m_LitLoc.lightDir          = gl.GetUniformLocation(m_LitSceneProgram, "uLightDir");
    m_LitLoc.lightColor        = gl.GetUniformLocation(m_LitSceneProgram, "uLightColor");
    m_LitLoc.viewPos           = gl.GetUniformLocation(m_LitSceneProgram, "uViewPos");
    m_LitLoc.clockTime         = gl.GetUniformLocation(m_LitSceneProgram, "uClockTime");
    m_LitLoc.shadowQuality     = gl.GetUniformLocation(m_LitSceneProgram, "uShadowQuality");
    m_LitLoc.shadowMap0        = gl.GetUniformLocation(m_LitSceneProgram, "uShadowMap0");
    m_LitLoc.shadowMap1        = gl.GetUniformLocation(m_LitSceneProgram, "uShadowMap1");
    m_LitLoc.lightCount        = gl.GetUniformLocation(m_LitSceneProgram, "uLightCount");
    m_LitLoc.lightPosType      = gl.GetUniformLocation(m_LitSceneProgram, "uLightPosType");
    m_LitLoc.lightDirRange     = gl.GetUniformLocation(m_LitSceneProgram, "uLightDirRange");
    m_LitLoc.lightColorInt     = gl.GetUniformLocation(m_LitSceneProgram, "uLightColorInt");
    m_LitLoc.lightCone         = gl.GetUniformLocation(m_LitSceneProgram, "uLightCone");

    m_SkyLoc.invViewProj       = gl.GetUniformLocation(m_SkyboxProgram, "uInvViewProj");
    m_SkyLoc.sunDir            = gl.GetUniformLocation(m_SkyboxProgram, "uSunDir");
    m_SkyLoc.clockTime         = gl.GetUniformLocation(m_SkyboxProgram, "uClockTime");
    m_SkyLoc.is2D              = gl.GetUniformLocation(m_SkyboxProgram, "uIs2D");

    m_GridLoc.viewProj         = gl.GetUniformLocation(m_Grid2DProgram, "uViewProj");
    m_GridLoc.gridStep         = gl.GetUniformLocation(m_Grid2DProgram, "uGridStep");

    m_SsaoLoc.depthTex         = gl.GetUniformLocation(m_SsaoProgram, "uDepthTex");
    m_SsaoLoc.proj             = gl.GetUniformLocation(m_SsaoProgram, "uProj");
    m_SsaoLoc.invProj          = gl.GetUniformLocation(m_SsaoProgram, "uInvProj");
    m_SsaoLoc.texelSize        = gl.GetUniformLocation(m_SsaoProgram, "uTexelSize");
    m_SsaoLoc.sampleCount      = gl.GetUniformLocation(m_SsaoProgram, "uSampleCount");

    m_SsaoBlurLoc.inputTex     = gl.GetUniformLocation(m_SsaoBlurProgram, "uInputTex");
    m_SsaoBlurLoc.direction    = gl.GetUniformLocation(m_SsaoBlurProgram, "uDirection");

    m_BloomBrightLoc.hdrTex    = gl.GetUniformLocation(m_BloomBrightProgram, "uHdrTex");
    m_BloomBrightLoc.threshold = gl.GetUniformLocation(m_BloomBrightProgram, "uThreshold");

    m_BloomBlurLoc.inputTex    = gl.GetUniformLocation(m_BloomBlurProgram, "uInputTex");
    m_BloomBlurLoc.direction   = gl.GetUniformLocation(m_BloomBlurProgram, "uDirection");

    m_PostLoc.hdrTex           = gl.GetUniformLocation(m_PostCompositeProgram, "uHdrTex");
    m_PostLoc.bloomTex         = gl.GetUniformLocation(m_PostCompositeProgram, "uBloomTex");
    m_PostLoc.ssaoTex          = gl.GetUniformLocation(m_PostCompositeProgram, "uSsaoTex");
    m_PostLoc.acesEnabled      = gl.GetUniformLocation(m_PostCompositeProgram, "uAcesEnabled");
    m_PostLoc.bloomEnabled     = gl.GetUniformLocation(m_PostCompositeProgram, "uBloomEnabled");
    m_PostLoc.bloomIntensity   = gl.GetUniformLocation(m_PostCompositeProgram, "uBloomIntensity");
    m_PostLoc.ssaoEnabled      = gl.GetUniformLocation(m_PostCompositeProgram, "uSsaoEnabled");
    m_PostLoc.ssaoStrength     = gl.GetUniformLocation(m_PostCompositeProgram, "uSsaoStrength");
    m_PostLoc.exposure         = gl.GetUniformLocation(m_PostCompositeProgram, "uExposure");
}

bool SceneRenderer::InitializeGPU(SEGLProcLoader loader, void* userData, std::string* outError) {
    ShutdownGPU();

    if (!InitializeGLProcs(loader, userData)) {
        if (outError) *outError = "Failed to load OpenGL 3.3 Core functions from active context";
        return false;
    }

    const char* glRenderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    m_GLRendererName = glRenderer ? glRenderer : "OpenGL 3.3 Core";

    if (!m_ShadowMap.Initialize(ShadowMap::kDefaultShadowResolution, outError)) {
        ShutdownGPU();
        return false;
    }

    m_LitSceneProgram = CompileGLSLProgram(kPbrVertSrc, kPbrFragSrc, outError);
    m_SkyboxProgram = CompileGLSLProgram(kSkyboxVertSrc, kSkyboxFragSrc, outError);
    m_Grid2DProgram = CompileGLSLProgram(kGrid2DVertSrc, kGrid2DFragSrc, outError);
    m_SsaoProgram = CompileGLSLProgram(kFullscreenVertSrc, kSsaoFragSrc, outError);
    m_SsaoBlurProgram = CompileGLSLProgram(kFullscreenVertSrc, kSsaoBlurFragSrc, outError);
    m_BloomBrightProgram = CompileGLSLProgram(kFullscreenVertSrc, kBloomBrightFragSrc, outError);
    m_BloomBlurProgram = CompileGLSLProgram(kFullscreenVertSrc, kBloomBlurFragSrc, outError);
    m_PostCompositeProgram = CompileGLSLProgram(kFullscreenVertSrc, kPostCompositeFragSrc, outError);

    if (!m_LitSceneProgram || !m_SkyboxProgram || !m_Grid2DProgram ||
        !m_SsaoProgram || !m_SsaoBlurProgram || !m_BloomBrightProgram ||
        !m_BloomBlurProgram || !m_PostCompositeProgram) {
        ShutdownGPU();
        return false;
    }

    CacheAllUniformLocations();
    m_DefaultFlatNormalTex = CreateDefaultFlatNormalTexture();

    std::vector<float> verts;
    verts.reserve(2048);
    BuildCubeMesh(verts);     UploadMesh(verts, m_CubeVAO, m_CubeVBO, m_CubeVertCount); verts.clear();
    BuildSphereMesh(verts);   UploadMesh(verts, m_SphereVAO, m_SphereVBO, m_SphereVertCount); verts.clear();
    BuildCylinderMesh(verts); UploadMesh(verts, m_CylinderVAO, m_CylinderVBO, m_CylinderVertCount); verts.clear();
    BuildWedgeMesh(verts);    UploadMesh(verts, m_WedgeVAO, m_WedgeVBO, m_WedgeVertCount); verts.clear();

    const float quadVerts[] = {
        -1.0f, -1.0f,  1.0f, -1.0f,  1.0f,  1.0f,
         1.0f,  1.0f, -1.0f,  1.0f, -1.0f, -1.0f
    };
    auto& gl = GetGL();
    gl.GenVertexArrays(1, &m_QuadVAO);
    gl.GenBuffers(1, &m_QuadVBO);
    gl.BindVertexArray(m_QuadVAO);
    gl.BindBuffer(GL_ARRAY_BUFFER, m_QuadVBO);
    gl.BufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    gl.EnableVertexAttribArray(0);
    gl.BindVertexArray(0);

    m_RenderQueue.reserve(256);

#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    m_ImGuiInitialized = ImGui_ImplOpenGL3_Init("#version 330 core");
#endif

    m_Initialized = true;
    return AllocateFramebuffers(1280, 720, true, outError);
}

void SceneRenderer::DestroyFramebuffers() {
    auto& gl = GetGL();
    auto delFbo = [&](GLuint& f) { if (f && gl.DeleteFramebuffers) { gl.DeleteFramebuffers(1, &f); f = 0; } };
    auto delRbo = [&](GLuint& r) { if (r && gl.DeleteRenderbuffers) { gl.DeleteRenderbuffers(1, &r); r = 0; } };
    auto delTex = [&](GLuint& t) { if (t) { glDeleteTextures(1, &t); t = 0; } };

    delFbo(m_MsaaHdrFBO);
    delRbo(m_MsaaHdrColorRBO);
    delRbo(m_MsaaHdrDepthRBO);

    delFbo(m_HdrFBO);
    delTex(m_HdrColorTex);
    delTex(m_HdrDepthTex);

    for (int i = 0; i < 2; ++i) {
        delFbo(m_BloomFBO[i]);
        delTex(m_BloomTex[i]);
        delFbo(m_SsaoFBO[i]);
        delTex(m_SsaoTex[i]);
    }

    delFbo(m_ResolveFBO);
    delTex(m_ResolveColorTex);

    m_Width = 0;
    m_Height = 0;
    m_HalfWidth = 0;
    m_HalfHeight = 0;
    m_AllocatedMsaa = false;
}

bool SceneRenderer::AllocateFramebuffers(std::uint32_t width, std::uint32_t height, bool useMsaa, std::string* outError) {
    if (!m_Initialized) return false;
    width = std::clamp(width, 64u, 7680u);
    height = std::clamp(height, 64u, 4320u);
    if (width == m_Width && height == m_Height && useMsaa == m_AllocatedMsaa && m_HdrFBO != 0 && m_ResolveFBO != 0) {
        return true;
    }

    DestroyFramebuffers();
    auto& gl = GetGL();

    // 1. Optional 4x MSAA HDR FBO (High quality)
    if (useMsaa) {
        gl.GenFramebuffers(1, &m_MsaaHdrFBO);
        gl.BindFramebuffer(GL_FRAMEBUFFER, m_MsaaHdrFBO);

        gl.GenRenderbuffers(1, &m_MsaaHdrColorRBO);
        gl.BindRenderbuffer(GL_RENDERBUFFER, m_MsaaHdrColorRBO);
        gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA16F, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_MsaaHdrColorRBO);

        gl.GenRenderbuffers(1, &m_MsaaHdrDepthRBO);
        gl.BindRenderbuffer(GL_RENDERBUFFER, m_MsaaHdrDepthRBO);
        gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_MsaaHdrDepthRBO);

        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
            gl.DeleteFramebuffers(1, &m_MsaaHdrFBO); m_MsaaHdrFBO = 0;
            gl.DeleteRenderbuffers(1, &m_MsaaHdrColorRBO); m_MsaaHdrColorRBO = 0;
            gl.DeleteRenderbuffers(1, &m_MsaaHdrDepthRBO); m_MsaaHdrDepthRBO = 0;
            useMsaa = false; // clean fallback to non-MSAA HDR
        }
    }

    // 2. Main Resolved HDR FBO (GL_RGBA16F + GL_DEPTH_COMPONENT24 texture for SSAO)
    gl.GenFramebuffers(1, &m_HdrFBO);
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_HdrFBO);

    glGenTextures(1, &m_HdrColorTex);
    glBindTexture(GL_TEXTURE_2D, m_HdrColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_HdrColorTex, 0);

    glGenTextures(1, &m_HdrDepthTex);
    glBindTexture(GL_TEXTURE_2D, m_HdrDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_HdrDepthTex, 0);

    if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        if (outError) *outError = "HDR floating-point framebuffer incomplete";
        DestroyFramebuffers();
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        return false;
    }

    // 3. Half-resolution Bloom & SSAO ping-pong FBOs
    m_HalfWidth = std::max(width / 2, 32u);
    m_HalfHeight = std::max(height / 2, 32u);
    for (int i = 0; i < 2; ++i) {
        gl.GenFramebuffers(1, &m_BloomFBO[i]);
        gl.BindFramebuffer(GL_FRAMEBUFFER, m_BloomFBO[i]);
        glGenTextures(1, &m_BloomTex[i]);
        glBindTexture(GL_TEXTURE_2D, m_BloomTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, static_cast<GLsizei>(m_HalfWidth), static_cast<GLsizei>(m_HalfHeight), 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_BloomTex[i], 0);

        gl.GenFramebuffers(1, &m_SsaoFBO[i]);
        gl.BindFramebuffer(GL_FRAMEBUFFER, m_SsaoFBO[i]);
        glGenTextures(1, &m_SsaoTex[i]);
        glBindTexture(GL_TEXTURE_2D, m_SsaoTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, static_cast<GLsizei>(m_HalfWidth), static_cast<GLsizei>(m_HalfHeight), 0, GL_RED, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_SsaoTex[i], 0);
    }

    // 4. Final LDR Resolve FBO (RGBA8)
    gl.GenFramebuffers(1, &m_ResolveFBO);
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_ResolveFBO);
    glGenTextures(1, &m_ResolveColorTex);
    glBindTexture(GL_TEXTURE_2D, m_ResolveColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_ResolveColorTex, 0);

    GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        if (outError) *outError = "LDR Resolve framebuffer incomplete";
        DestroyFramebuffers();
        return false;
    }

    m_Width = width;
    m_Height = height;
    m_AllocatedMsaa = useMsaa;
    return true;
}

bool SceneRenderer::Resize(std::uint32_t width, std::uint32_t height, std::string* outError) {
    return AllocateFramebuffers(width, height, m_AllocatedMsaa, outError);
}

void SceneRenderer::ShutdownGPU() {
    if (!m_Initialized) return;

#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    if (m_ImGuiInitialized) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui::DestroyContext();
        m_ImGuiInitialized = false;
    }
#endif

    DestroyFramebuffers();
    m_ShadowMap.Shutdown();

    auto& gl = GetGL();
    auto delProg = [&](GLuint& p) { if (p && gl.DeleteProgram) { gl.DeleteProgram(p); p = 0; } };
    auto delMesh = [&](GLuint& vao, GLuint& vbo) {
        if (vao && gl.DeleteVertexArrays) { gl.DeleteVertexArrays(1, &vao); vao = 0; }
        if (vbo && gl.DeleteBuffers) { gl.DeleteBuffers(1, &vbo); vbo = 0; }
    };

    delProg(m_LitSceneProgram);
    delProg(m_SkyboxProgram);
    delProg(m_Grid2DProgram);
    delProg(m_SsaoProgram);
    delProg(m_SsaoBlurProgram);
    delProg(m_BloomBrightProgram);
    delProg(m_BloomBlurProgram);
    delProg(m_PostCompositeProgram);

    delMesh(m_CubeVAO, m_CubeVBO);
    delMesh(m_SphereVAO, m_SphereVBO);
    delMesh(m_CylinderVAO, m_CylinderVBO);
    delMesh(m_WedgeVAO, m_WedgeVBO);
    delMesh(m_QuadVAO, m_QuadVBO);

    for (auto& kv : m_NormalMapCache) {
        if (kv.second && kv.second != m_DefaultFlatNormalTex) {
            glDeleteTextures(1, &kv.second);
        }
    }
    m_NormalMapCache.clear();
    if (m_DefaultFlatNormalTex) {
        glDeleteTextures(1, &m_DefaultFlatNormalTex);
        m_DefaultFlatNormalTex = 0;
    }

    m_Initialized = false;
}

Mat4 SceneRenderer::BuildPartModelMatrix(const Scene::PartInstance& part) {
    Mat4 m = Mat4::identity();
    const Vec3 r = part.rotation();
    constexpr float kDeg2Rad = kPi / 180.0f;
    const float rx = r.x * kDeg2Rad, ry = r.y * kDeg2Rad, rz = r.z * kDeg2Rad;
    const float cx = std::cos(rx), sx = std::sin(rx);
    const float cy = std::cos(ry), sy = std::sin(ry);
    const float cz = std::cos(rz), sz = std::sin(rz);

    Mat4 rMat = Mat4::identity();
    rMat.m[0] = cy * cz;                      rMat.m[4] = sx * sy * cz - cx * sz; rMat.m[8]  = cx * sy * cz + sx * sz;
    rMat.m[1] = cy * sz;                      rMat.m[5] = sx * sy * sz + cx * cz; rMat.m[9]  = cx * sy * sz - sx * cz;
    rMat.m[2] = -sy;                          rMat.m[6] = sx * cy;                rMat.m[10] = cx * cy;

    const Vec3 sc = part.size();
    m.m[0] = rMat.m[0] * sc.x; m.m[1] = rMat.m[1] * sc.x; m.m[2]  = rMat.m[2]  * sc.x;
    m.m[4] = rMat.m[4] * sc.y; m.m[5] = rMat.m[5] * sc.y; m.m[6]  = rMat.m[6]  * sc.y;
    m.m[8] = rMat.m[8] * sc.z; m.m[9] = rMat.m[9] * sc.z; m.m[10] = rMat.m[10] * sc.z;

    const Vec3 pos = part.position();
    m.m[12] = pos.x;
    m.m[13] = pos.y;
    m.m[14] = pos.z;
    return m;
}

void SceneRenderer::ExtractFrustumPlanes(const Mat4& vp, FrustumPlane outPlanes[6]) {
    const float* m = vp.m.data();
    // Column-major Gribb-Hartmann frustum extraction
    auto setPlane = [&](int idx, float a, float b, float c, float d) {
        float len = std::sqrt(a * a + b * b + c * c);
        if (len > 1e-6f) {
            outPlanes[idx] = {a / len, b / len, c / len, d / len};
        } else {
            outPlanes[idx] = {0.0f, 1.0f, 0.0f, 1.0f};
        }
    };
    setPlane(0, m[3] + m[0], m[7] + m[4], m[11] + m[8],  m[15] + m[12]); // Left
    setPlane(1, m[3] - m[0], m[7] - m[4], m[11] - m[8],  m[15] - m[12]); // Right
    setPlane(2, m[3] + m[1], m[7] + m[5], m[11] + m[9],  m[15] + m[13]); // Bottom
    setPlane(3, m[3] - m[1], m[7] - m[5], m[11] - m[9],  m[15] - m[13]); // Top
    setPlane(4, m[3] + m[2], m[7] + m[6], m[11] + m[10], m[15] + m[14]); // Near
    setPlane(5, m[3] - m[2], m[7] - m[6], m[11] - m[10], m[15] - m[14]); // Far
}

bool SceneRenderer::IsSphereInFrustum(const FrustumPlane planes[6], const Vec3& center, float radius) {
    for (int i = 0; i < 6; ++i) {
        float dist = planes[i].a * center.x + planes[i].b * center.y + planes[i].c * center.z + planes[i].d;
        if (dist < -radius) return false;
    }
    return true;
}

void SceneRenderer::CollectVisibleParts(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                        std::uint64_t selectedUuid,
                                        const FrustumPlane planes[6],
                                        std::uint32_t& outTotalParts,
                                        std::uint32_t& outCulledParts) {
    m_RenderQueue.clear();
    outTotalParts = 0;
    outCulledParts = 0;
    if (!dataModel || !dataModel->workspace()) return;

    for (const auto& child : dataModel->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(child);
        if (!part) continue;
        ++outTotalParts;

        const Vec3 sz = part->size();
        const float radius = 0.5f * std::sqrt(sz.x * sz.x + sz.y * sz.y + sz.z * sz.z) * 1.15f;
        const bool isBaseplate = (part->name() == "Baseplate");
        if (!isBaseplate && !IsSphereInFrustum(planes, part->position(), radius)) {
            ++outCulledParts;
            continue;
        }

        RenderItem item;
        item.part = part.get();
        item.meshType = ShapeToMeshType(part->shape());
        item.isBaseplate = isBaseplate;
        item.isSelected = (part->uuid() == selectedUuid);
        item.model = BuildPartModelMatrix(*part);
        item.worldCenter = part->position();
        item.boundingRadius = radius;
        m_RenderQueue.push_back(item);
    }

    // Sort by meshType to eliminate redundant VAO binds
    std::sort(m_RenderQueue.begin(), m_RenderQueue.end(), [](const RenderItem& a, const RenderItem& b) {
        return a.meshType < b.meshType;
    });
}

void SceneRenderer::DrawShadowCascade(int cascadeIndex,
                                      const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                      const Vec3& focusCenter,
                                      float cascadeRadius,
                                      std::uint32_t& outDrawCalls) {
    if (!dataModel || !dataModel->workspace()) return;
    auto& gl = GetGL();
    m_ShadowMap.BeginShadowPass(cascadeIndex);
    const GLint modelLoc = m_ShadowMap.GetDepthModelLoc();

    // Collect shadow casters inside cascade sphere, sorted by meshType
    std::vector<RenderItem> shadowQueue;
    shadowQueue.reserve(m_RenderQueue.size() + 16);
    const float maxDist = cascadeRadius * 1.55f;

    for (const auto& child : dataModel->workspace()->children()) {
        auto part = std::dynamic_pointer_cast<Scene::PartInstance>(child);
        if (!part) continue;
        const Vec3 sz = part->size();
        const float rad = 0.5f * std::sqrt(sz.x * sz.x + sz.y * sz.y + sz.z * sz.z);
        Vec3 diff = part->position() - focusCenter;
        if (diff.length() > maxDist + rad) continue;

        RenderItem item;
        item.part = part.get();
        item.meshType = ShapeToMeshType(part->shape());
        item.model = BuildPartModelMatrix(*part);
        shadowQueue.push_back(item);
    }

    std::sort(shadowQueue.begin(), shadowQueue.end(), [](const RenderItem& a, const RenderItem& b) {
        return a.meshType < b.meshType;
    });

    int boundMesh = -1;
    GLsizei boundVerts = 0;
    for (const auto& item : shadowQueue) {
        if (item.meshType != boundMesh) {
            boundMesh = item.meshType;
            GLuint vao = m_CubeVAO;
            boundVerts = m_CubeVertCount;
            if (boundMesh == 1) { vao = m_SphereVAO; boundVerts = m_SphereVertCount; }
            else if (boundMesh == 2) { vao = m_CylinderVAO; boundVerts = m_CylinderVertCount; }
            else if (boundMesh == 3) { vao = m_WedgeVAO; boundVerts = m_WedgeVertCount; }
            gl.BindVertexArray(vao);
        }
        if (modelLoc >= 0) {
            gl.UniformMatrix4fv(modelLoc, 1, GL_FALSE, item.model.m.data());
        }
        glDrawArrays(GL_TRIANGLES, 0, boundVerts);
        ++outDrawCalls;
    }
    gl.BindVertexArray(0);
}

void SceneRenderer::DrawMainPbrPass(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                                    const Camera::EditorCamera& camera,
                                    const SceneRenderConfig& config,
                                    bool useSecondCascade,
                                    std::uint32_t& outDrawCalls) {
    auto& gl = GetGL();
    gl.UseProgram(m_LitSceneProgram);

    const Mat4 view = camera.GetViewMatrix();
    const Mat4 proj = camera.GetProjectionMatrix();
    const Vec3 sunDir = m_ShadowMap.GetLightDirection();
    const Vec3 sunCol = config.lightTint * (config.lightBrightness * 0.85f);

    gl.UniformMatrix4fv(m_LitLoc.view, 1, GL_FALSE, view.m.data());
    gl.UniformMatrix4fv(m_LitLoc.projection, 1, GL_FALSE, proj.m.data());
    gl.UniformMatrix4fv(m_LitLoc.lightSpace0, 1, GL_FALSE, m_ShadowMap.GetLightSpaceMatrix(0).m.data());
    gl.UniformMatrix4fv(m_LitLoc.lightSpace1, 1, GL_FALSE, m_ShadowMap.GetLightSpaceMatrix(1).m.data());
    gl.Uniform1f(m_LitLoc.cascadeSplit, m_ShadowMap.GetCascadeSplitDistance());
    gl.Uniform1i(m_LitLoc.useSecondCascade, useSecondCascade ? 1 : 0);

    gl.Uniform3f(m_LitLoc.lightDir, sunDir.x, sunDir.y, sunDir.z);
    gl.Uniform3f(m_LitLoc.lightColor, sunCol.x, sunCol.y, sunCol.z);
    const Vec3 camPos = camera.GetPosition();
    gl.Uniform3f(m_LitLoc.viewPos, camPos.x, camPos.y, camPos.z);
    gl.Uniform1f(m_LitLoc.clockTime, config.clockTime);
    gl.Uniform1i(m_LitLoc.shadowQuality, config.shadowQuality);

    // Bind shadow maps to units 0 & 1
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_ShadowMap.GetDepthTextureID(0));
    gl.Uniform1i(m_LitLoc.shadowMap0, 0);

    gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_ShadowMap.GetDepthTextureID(1));
    gl.Uniform1i(m_LitLoc.shadowMap1, 1);

    // Collect dynamic lights from Workspace & Lighting
    float posType[kMaxDynamicLights * 4]{};
    float dirRange[kMaxDynamicLights * 4]{};
    float colorInt[kMaxDynamicLights * 4]{};
    float cone[kMaxDynamicLights * 4]{};
    int lightCount = 0;

    auto scanLights = [&](const std::shared_ptr<Scene::Instance>& container) {
        if (!container) return;
        for (const auto& ch : container->children()) {
            if (lightCount >= kMaxDynamicLights) break;
            auto light = std::dynamic_pointer_cast<Scene::LightInstance>(ch);
            if (!light || !light->enabled()) continue;
            const int i = lightCount++;
            const Vec3 p = light->position();
            const Vec3 d = light->direction();
            const Vec3 c = light->color();
            posType[i * 4 + 0] = p.x; posType[i * 4 + 1] = p.y; posType[i * 4 + 2] = p.z;
            posType[i * 4 + 3] = static_cast<float>(light->lightType());
            dirRange[i * 4 + 0] = d.x; dirRange[i * 4 + 1] = d.y; dirRange[i * 4 + 2] = d.z;
            dirRange[i * 4 + 3] = light->range();
            colorInt[i * 4 + 0] = c.x; colorInt[i * 4 + 1] = c.y; colorInt[i * 4 + 2] = c.z;
            colorInt[i * 4 + 3] = light->intensity();
            cone[i * 4 + 0] = std::cos(light->innerConeDeg() * kPi / 180.0f);
            cone[i * 4 + 1] = std::cos(light->outerConeDeg() * kPi / 180.0f);
        }
    };
    if (dataModel) {
        scanLights(dataModel->workspace());
        scanLights(dataModel->lighting());
    }
    m_LastLightCount = static_cast<std::uint32_t>(lightCount);
    gl.Uniform1i(m_LitLoc.lightCount, lightCount);
    if (lightCount > 0 && gl.Uniform4fv) {
        gl.Uniform4fv(m_LitLoc.lightPosType, lightCount, posType);
        gl.Uniform4fv(m_LitLoc.lightDirRange, lightCount, dirRange);
        gl.Uniform4fv(m_LitLoc.lightColorInt, lightCount, colorInt);
        gl.Uniform4fv(m_LitLoc.lightCone, lightCount, cone);
    }

    gl.ActiveTexture(GL_TEXTURE2);
    gl.Uniform1i(m_LitLoc.normalMap, 2);
    GLuint boundNormalTex = 0;

    int boundMesh = -1;
    GLsizei boundVerts = 0;
    for (const auto& item : m_RenderQueue) {
        const auto* part = item.part;
        if (item.meshType != boundMesh) {
            boundMesh = item.meshType;
            GLuint vao = m_CubeVAO;
            boundVerts = m_CubeVertCount;
            if (boundMesh == 1) { vao = m_SphereVAO; boundVerts = m_SphereVertCount; }
            else if (boundMesh == 2) { vao = m_CylinderVAO; boundVerts = m_CylinderVertCount; }
            else if (boundMesh == 3) { vao = m_WedgeVAO; boundVerts = m_WedgeVertCount; }
            gl.BindVertexArray(vao);
        }

        const bool hasNormalMap = !part->normalMapPath().empty();
        GLuint normalTex = hasNormalMap ? GetOrLoadNormalMap(part->normalMapPath()) : m_DefaultFlatNormalTex;
        if (normalTex != boundNormalTex) {
            glBindTexture(GL_TEXTURE_2D, normalTex);
            boundNormalTex = normalTex;
        }

        const Vec3 col = part->color();
        const Vec3 em = part->emissiveColor();
        gl.UniformMatrix4fv(m_LitLoc.model, 1, GL_FALSE, item.model.m.data());
        gl.Uniform3f(m_LitLoc.objectColor, col.x, col.y, col.z);
        gl.Uniform1f(m_LitLoc.roughness, part->roughness());
        gl.Uniform1f(m_LitLoc.metallic, part->metallic());
        gl.Uniform1f(m_LitLoc.ao, part->ao());
        gl.Uniform3f(m_LitLoc.emissiveColor, em.x, em.y, em.z);
        gl.Uniform1f(m_LitLoc.emissiveStrength, part->emissiveStrength());
        gl.Uniform1f(m_LitLoc.normalStrength, part->normalStrength());
        gl.Uniform1i(m_LitLoc.useNormalMap, hasNormalMap ? 1 : 0);
        gl.Uniform1i(m_LitLoc.isBaseplate, item.isBaseplate ? 1 : 0);
        gl.Uniform1i(m_LitLoc.isSelected, item.isSelected ? 1 : 0);

        glDrawArrays(GL_TRIANGLES, 0, boundVerts);
        ++outDrawCalls;
    }

    gl.BindVertexArray(0);
}

void SceneRenderer::RunSsaoPass(const Mat4& proj, const Mat4& invProj, int sampleCount) {
    auto& gl = GetGL();
    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, static_cast<GLsizei>(m_HalfWidth), static_cast<GLsizei>(m_HalfHeight));

    // Pass 1: Raw SSAO into m_SsaoFBO[0]
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_SsaoFBO[0]);
    gl.UseProgram(m_SsaoProgram);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_HdrDepthTex);
    gl.Uniform1i(m_SsaoLoc.depthTex, 0);
    gl.UniformMatrix4fv(m_SsaoLoc.proj, 1, GL_FALSE, proj.m.data());
    gl.UniformMatrix4fv(m_SsaoLoc.invProj, 1, GL_FALSE, invProj.m.data());
    if (gl.Uniform2f) {
        gl.Uniform2f(m_SsaoLoc.texelSize, 1.0f / static_cast<float>(m_Width), 1.0f / static_cast<float>(m_Height));
    }
    gl.Uniform1i(m_SsaoLoc.sampleCount, sampleCount);
    gl.BindVertexArray(m_QuadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Pass 2: Horizontal blur -> m_SsaoFBO[1]
    gl.UseProgram(m_SsaoBlurProgram);
    gl.Uniform1i(m_SsaoBlurLoc.inputTex, 0);
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_SsaoFBO[1]);
    glBindTexture(GL_TEXTURE_2D, m_SsaoTex[0]);
    if (gl.Uniform2f) gl.Uniform2f(m_SsaoBlurLoc.direction, 1.0f / static_cast<float>(m_HalfWidth), 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Pass 3: Vertical blur -> m_SsaoFBO[0]
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_SsaoFBO[0]);
    glBindTexture(GL_TEXTURE_2D, m_SsaoTex[1]);
    if (gl.Uniform2f) gl.Uniform2f(m_SsaoBlurLoc.direction, 0.0f, 1.0f / static_cast<float>(m_HalfHeight));
    glDrawArrays(GL_TRIANGLES, 0, 6);

    gl.BindVertexArray(0);
}

void SceneRenderer::RunBloomPass(float threshold, int blurIterations) {
    auto& gl = GetGL();
    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, static_cast<GLsizei>(m_HalfWidth), static_cast<GLsizei>(m_HalfHeight));

    // Bright extract -> m_BloomFBO[0]
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_BloomFBO[0]);
    gl.UseProgram(m_BloomBrightProgram);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_HdrColorTex);
    gl.Uniform1i(m_BloomBrightLoc.hdrTex, 0);
    gl.Uniform1f(m_BloomBrightLoc.threshold, threshold);
    gl.BindVertexArray(m_QuadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Ping-pong separable Gaussian blur
    gl.UseProgram(m_BloomBlurProgram);
    gl.Uniform1i(m_BloomBlurLoc.inputTex, 0);
    const float invW = 1.0f / static_cast<float>(m_HalfWidth);
    const float invH = 1.0f / static_cast<float>(m_HalfHeight);
    for (int i = 0; i < blurIterations; ++i) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, m_BloomFBO[1]);
        glBindTexture(GL_TEXTURE_2D, m_BloomTex[0]);
        if (gl.Uniform2f) gl.Uniform2f(m_BloomBlurLoc.direction, invW * 1.5f, 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        gl.BindFramebuffer(GL_FRAMEBUFFER, m_BloomFBO[0]);
        glBindTexture(GL_TEXTURE_2D, m_BloomTex[1]);
        if (gl.Uniform2f) gl.Uniform2f(m_BloomBlurLoc.direction, 0.0f, invH * 1.5f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    gl.BindVertexArray(0);
}

void SceneRenderer::RunPostCompositePass(const SceneRenderConfig& config, bool doBloom, bool doSsao) {
    auto& gl = GetGL();
    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height));
    gl.BindFramebuffer(GL_FRAMEBUFFER, m_ResolveFBO);

    gl.UseProgram(m_PostCompositeProgram);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_HdrColorTex);
    gl.Uniform1i(m_PostLoc.hdrTex, 0);

    gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_BloomTex[0]);
    gl.Uniform1i(m_PostLoc.bloomTex, 1);

    gl.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_SsaoTex[0]);
    gl.Uniform1i(m_PostLoc.ssaoTex, 2);

    gl.Uniform1i(m_PostLoc.acesEnabled, config.acesEnabled ? 1 : 0);
    gl.Uniform1i(m_PostLoc.bloomEnabled, doBloom ? 1 : 0);
    gl.Uniform1f(m_PostLoc.bloomIntensity, config.bloomIntensity);
    gl.Uniform1i(m_PostLoc.ssaoEnabled, doSsao ? 1 : 0);
    gl.Uniform1f(m_PostLoc.ssaoStrength, config.ssaoStrength);
    gl.Uniform1f(m_PostLoc.exposure, config.exposure);

    gl.BindVertexArray(m_QuadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    gl.BindVertexArray(0);
}

void SceneRenderer::Render(const std::shared_ptr<Scene::DataModelRoot>& dataModel,
                           const Camera::EditorCamera& camera,
                           std::uint64_t selectedUuid,
                           const SceneRenderConfig& config,
                           GLuint targetFBO,
                           std::uint32_t targetW,
                           std::uint32_t targetH,
                           float dtSeconds,
                           SESimulationState simState) {
    if (!m_Initialized || targetW == 0 || targetH == 0) return;

    // Resolve quality tier settings
    const bool is2D = (config.templateType == SE_TEMPLATE_2D_GAME);
    const bool wantMsaa = (!is2D && config.quality == SE_QUALITY_HIGH);
    const std::uint32_t desiredShadowRes = (config.quality == SE_QUALITY_LOW || config.shadowQuality <= 1) ? 1024u : 2048u;
    const bool useSecondCascade = (!is2D && config.shadowQuality > 0 && config.quality != SE_QUALITY_LOW);
    const bool doBloom = (!is2D && config.bloomEnabled && config.quality != SE_QUALITY_LOW);
    const bool doSsao  = (!is2D && config.ssaoEnabled && config.quality != SE_QUALITY_LOW);

    if (m_Width != targetW || m_Height != targetH || m_AllocatedMsaa != wantMsaa) {
        AllocateFramebuffers(targetW, targetH, wantMsaa, nullptr);
    }
    if (m_ShadowMap.GetResolution() != desiredShadowRes) {
        m_ShadowMap.SetResolution(desiredShadowRes, nullptr);
    }

    auto& gl = GetGL();
    std::uint32_t drawCalls = 0;
    std::uint32_t totalParts = 0;
    std::uint32_t culledParts = 0;

    m_ShadowMap.UpdateLightFromClockTime(config.clockTime);
    const Vec3 focusCenter = camera.GetPosition() + camera.GetForward() * 14.0f;
    const float nearRadius = (config.quality == SE_QUALITY_LOW) ? 55.0f : 24.0f;
    const float farRadius = 95.0f;
    m_ShadowMap.UpdateLightSpaceMatrix({focusCenter.x, 0.0f, focusCenter.z}, nearRadius, farRadius);

    // 1. Cascaded Shadow Map Pass(es)
    if (config.shadowQuality > 0 && !is2D) {
        DrawShadowCascade(0, dataModel, {focusCenter.x, 0.0f, focusCenter.z}, nearRadius, drawCalls);
        if (useSecondCascade) {
            DrawShadowCascade(1, dataModel, {focusCenter.x, 0.0f, focusCenter.z}, farRadius, drawCalls);
        }
    }

    // 2. Main HDR Geometry Pass
    const GLuint geomFBO = (m_AllocatedMsaa && m_MsaaHdrFBO != 0) ? m_MsaaHdrFBO : m_HdrFBO;
    gl.BindFramebuffer(GL_FRAMEBUFFER, geomFBO);
    glViewport(0, 0, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height));
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClearColor(0.015f, 0.015f, 0.017f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const Mat4 view = camera.GetViewMatrix();
    const Mat4 proj = camera.GetProjectionMatrix();
    const Mat4 viewProj = MultiplyMat4(proj, view);
    const Mat4 invViewProj = InvertMat4(viewProj);

    // 2a. Procedural Physical Skybox
    glDepthMask(GL_FALSE);
    gl.UseProgram(m_SkyboxProgram);
    gl.UniformMatrix4fv(m_SkyLoc.invViewProj, 1, GL_FALSE, invViewProj.m.data());
    const Vec3 sunDir = m_ShadowMap.GetLightDirection();
    gl.Uniform3f(m_SkyLoc.sunDir, sunDir.x, sunDir.y, sunDir.z);
    gl.Uniform1f(m_SkyLoc.clockTime, config.clockTime);
    gl.Uniform1i(m_SkyLoc.is2D, is2D ? 1 : 0);
    gl.BindVertexArray(m_QuadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    gl.BindVertexArray(0);
    glDepthMask(GL_TRUE);
    ++drawCalls;

    // 2b. Optional 2D Grid
    if (is2D && config.showGrid) {
        gl.UseProgram(m_Grid2DProgram);
        gl.UniformMatrix4fv(m_GridLoc.viewProj, 1, GL_FALSE, viewProj.m.data());
        gl.Uniform1f(m_GridLoc.gridStep, config.grid2DStep);
        gl.BindVertexArray(m_QuadVAO);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        gl.BindVertexArray(0);
        ++drawCalls;
    }

    // 2c. Frustum-culled, VAO-sorted PBR Geometry
    FrustumPlane planes[6];
    ExtractFrustumPlanes(viewProj, planes);
    CollectVisibleParts(dataModel, selectedUuid, planes, totalParts, culledParts);
    DrawMainPbrPass(dataModel, camera, config, useSecondCascade, drawCalls);

    // 3. Resolve MSAA HDR -> Single-sample HDR texture (+ depth for SSAO)
    if (m_AllocatedMsaa && m_MsaaHdrFBO != 0) {
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_MsaaHdrFBO);
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_HdrFBO);
        gl.BlitFramebuffer(0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                           0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                           GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }

    // 4. HDR Post-Processing (SSAO + Bloom + ACES Tone Mapping -> m_ResolveFBO)
    if (doSsao) {
        const Mat4 invProj = InvertMat4(proj);
        RunSsaoPass(proj, invProj, (config.quality == SE_QUALITY_HIGH) ? 12 : 8);
    }
    if (doBloom) {
        RunBloomPass(config.bloomThreshold, (config.quality == SE_QUALITY_HIGH) ? 3 : 2);
    }
    RunPostCompositePass(config, doBloom, doSsao);

    // 5. Blit final LDR m_ResolveFBO -> Host targetFBO
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_ResolveFBO);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);
    gl.BlitFramebuffer(0, 0, static_cast<GLint>(m_Width), static_cast<GLint>(m_Height),
                       0, 0, static_cast<GLint>(targetW), static_cast<GLint>(targetH),
                       GL_COLOR_BUFFER_BIT, GL_LINEAR);
    gl.BindFramebuffer(GL_FRAMEBUFFER, targetFBO);
    glViewport(0, 0, static_cast<GLsizei>(targetW), static_cast<GLsizei>(targetH));

    m_LastDrawCalls = drawCalls;
    m_LastPartCount = totalParts;
    m_LastCulledCount = culledParts;

    if (m_ImGuiDebugVisible) {
        RenderImGuiDebugOverlay(camera, config, targetW, targetH, dtSeconds, simState);
    }
}

void SceneRenderer::RenderImGuiDebugOverlay(const Camera::EditorCamera& camera,
                                            const SceneRenderConfig& config,
                                            std::uint32_t targetW,
                                            std::uint32_t targetH,
                                            float dtSeconds,
                                            SESimulationState simState) {
#ifdef SPACE_ENGINE_ENABLE_IMGUI_DEBUG
    if (!m_ImGuiInitialized) return;

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(targetW), static_cast<float>(targetH));
    io.DeltaTime = std::max(dtSeconds, 1.0f / 240.0f);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::Begin("Engine Debug Overlay", nullptr,
                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
    ImGui::Text("Renderer: %s", m_GLRendererName.c_str());
    ImGui::Text("Viewport: %ux%u | Quality: %d", m_Width, m_Height, static_cast<int>(config.quality));
    ImGui::Text("Shadow Map: %ux%u (CSM=%s)", m_ShadowMap.GetResolution(), m_ShadowMap.GetResolution(),
                config.quality == SE_QUALITY_LOW ? "1" : "2");
    ImGui::Text("Draw Calls: %u | Parts: %u (Culled: %u) | Lights: %u",
                m_LastDrawCalls, m_LastPartCount, m_LastCulledCount, m_LastLightCount);
    ImGui::Text("Sim State: %d | ACES: %s | Bloom: %s | SSAO: %s",
                static_cast<int>(simState),
                config.acesEnabled ? "ON" : "OFF",
                config.bloomEnabled ? "ON" : "OFF",
                config.ssaoEnabled ? "ON" : "OFF");
    const Vec3 cp = camera.GetPosition();
    ImGui::Text("Camera: (%.2f, %.2f, %.2f)", cp.x, cp.y, cp.z);
    ImGui::End();

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#else
    (void)camera; (void)config; (void)targetW; (void)targetH; (void)dtSeconds; (void)simState;
#endif
}

bool SceneRenderer::CaptureResolvedRGBA(std::vector<std::uint8_t>& outRgbaTopDown,
                                        std::uint32_t& outWidth,
                                        std::uint32_t& outHeight) const {
    if (!m_Initialized || m_ResolveFBO == 0 || m_Width == 0 || m_Height == 0) {
        return false;
    }

    auto& gl = GetGL();
    std::vector<std::uint8_t> bottomUp(static_cast<std::size_t>(m_Width) * m_Height * 4);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, m_ResolveFBO);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, static_cast<GLsizei>(m_Width), static_cast<GLsizei>(m_Height), GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);

    outWidth = m_Width;
    outHeight = m_Height;
    outRgbaTopDown.resize(bottomUp.size());
    const std::size_t rowBytes = static_cast<std::size_t>(m_Width) * 4;
    for (std::uint32_t y = 0; y < m_Height; ++y) {
        std::memcpy(outRgbaTopDown.data() + static_cast<std::size_t>(y) * rowBytes,
                    bottomUp.data() + static_cast<std::size_t>(m_Height - 1 - y) * rowBytes,
                    rowBytes);
    }
    return true;
}

void SceneRenderer::FillRenderStats(const Camera::EditorCamera& camera,
                                    const SceneRenderConfig& config,
                                    SERenderStats& outStats) const {
    outStats.viewportWidth = m_Width;
    outStats.viewportHeight = m_Height;
    outStats.shadowMapResolution = m_ShadowMap.GetResolution();
    outStats.drawCalls = m_LastDrawCalls;
    outStats.partCount = m_LastPartCount;
    outStats.culledPartCount = m_LastCulledCount;
    outStats.lightCount = m_LastLightCount;
    outStats.shadowQuality = config.shadowQuality;
    outStats.acesEnabled = config.acesEnabled ? 1 : 0;
    outStats.renderQuality = config.quality;
    outStats.bloomEnabled = (config.bloomEnabled && config.quality != SE_QUALITY_LOW) ? 1 : 0;
    outStats.ssaoEnabled = (config.ssaoEnabled && config.quality != SE_QUALITY_LOW) ? 1 : 0;
    outStats.imguiDebugAvailable = IsImGuiDebugCompiled() ? 1 : 0;
    outStats.imguiDebugVisible = m_ImGuiDebugVisible ? 1 : 0;
    const Vec3 cp = camera.GetPosition();
    outStats.cameraPosition = {cp.x, cp.y, cp.z};

    std::snprintf(outStats.glRenderer, sizeof(outStats.glRenderer), "%s", m_GLRendererName.c_str());

    const char* qName = (config.quality == SE_QUALITY_LOW) ? "Low" :
                        (config.quality == SE_QUALITY_MEDIUM) ? "Medium" : "High";
    std::string summary = "GL 3.3 PBR | " + std::string(qName);
    if (config.templateType == SE_TEMPLATE_2D_GAME) {
        summary = "GL 3.3 | 2D Ortho";
    } else {
        if (config.shadowQuality > 0) summary += (config.quality == SE_QUALITY_LOW ? " | PCF" : " | CSM");
        if (outStats.bloomEnabled) summary += " + Bloom";
        if (outStats.ssaoEnabled) summary += " + SSAO";
        if (config.acesEnabled) summary += " + ACES";
    }
    std::snprintf(outStats.renderSummary, sizeof(outStats.renderSummary), "%s", summary.c_str());
}

} // namespace SpaceEngine::Graphics
