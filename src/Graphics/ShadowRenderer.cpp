// File: src/Graphics/ShadowRenderer.cpp
#include "ShadowRenderer.hpp"
#include <cmath>

namespace SpaceEngine::Graphics {

Mat4 ShadowRenderer::MakeTransformMatrix(const Vec3& position, const Vec3& eulerDegrees, const Vec3& scale) {
    constexpr float kRad = 3.14159265358979323846f / 180.0f;
    float rx = eulerDegrees.x * kRad;
    float ry = eulerDegrees.y * kRad;
    float rz = eulerDegrees.z * kRad;

    float cx = std::cos(rx), sx = std::sin(rx);
    float cy = std::cos(ry), sy = std::sin(ry);
    float cz = std::cos(rz), sz = std::sin(rz);

    Mat4 res = Mat4::identity();
    res.m[0]  = (cy * cz) * scale.x;
    res.m[1]  = (cy * sz) * scale.x;
    res.m[2]  = (-sy)     * scale.x;

    res.m[4]  = (sx * sy * cz - cx * sz) * scale.y;
    res.m[5]  = (sx * sy * sz + cx * cz) * scale.y;
    res.m[6]  = (sx * cy)                * scale.y;

    res.m[8]  = (cx * sy * cz + sx * sz) * scale.z;
    res.m[9]  = (cx * sy * sz - sx * cz) * scale.z;
    res.m[10] = (cx * cy)                * scale.z;

    res.m[12] = position.x;
    res.m[13] = position.y;
    res.m[14] = position.z;
    return res;
}

std::string ShadowRenderer::GetLitSceneVertexShaderGLSL() {
    return R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat4 uLightSpaceMatrix;

out vec3 vWorldPos;
out vec3 vNormal;
out vec4 vFragPosLightSpace;

void main() {
    vec4 worldPos = uModel * vec4(aPos, 1.0);
    vWorldPos = worldPos.xyz;
    mat3 normalMatrix = transpose(inverse(mat3(uModel)));
    vNormal = normalize(normalMatrix * aNormal);
    vFragPosLightSpace = uLightSpaceMatrix * worldPos;
    gl_Position = uViewProj * worldPos;
})";
}

std::string ShadowRenderer::GetLitSceneFragmentShaderGLSL() {
    return R"(#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec4 vFragPosLightSpace;

uniform vec3  uCameraPos;
uniform vec3  uLightDir;
uniform vec3  uLightTint;
uniform float uLightBrightness;
uniform vec3  uBaseColor;
uniform float uRoughness;
uniform int   uIsBaseplate;
uniform int   uIsSelected;
uniform int   uShowGrid;
uniform int   uShadowQuality; // 2 = PCF 5x5 + Poisson, 1 = Mobile PCF 3x3, 0 = Off (2D)
uniform int   uEnableACES;    // 1 = ACES Filmic + fog, 0 = Lightweight Mobile
uniform int   uBackdropMode;  // 0 = Sky, 1 = Studio Showcase/Video, 2 = 2D Canvas
uniform sampler2D uShadowMap;

out vec4 FragColor;

const vec2 kPoissonDisk[16] = vec2[](
    vec2(-0.94201624, -0.39906216), vec2( 0.94558609, -0.76890725),
    vec2(-0.09418410, -0.92938870), vec2( 0.34495938,  0.29387760),
    vec2(-0.91588581,  0.45771432), vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543,  0.27676845), vec2( 0.97484398,  0.75648379),
    vec2( 0.44323325, -0.97511554), vec2( 0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023), vec2( 0.79197514,  0.19090188),
    vec2(-0.24188840,  0.99706507), vec2(-0.81409955,  0.91437590),
    vec2( 0.19984126,  0.78641367), vec2( 0.14383161, -0.14100790)
);

float ComputeDeepSoftShadow(vec4 fragPosLightSpace, vec3 normal, vec3 lightDir, vec3 worldPos) {
    if (uShadowQuality <= 0) {
        return 0.0;
    }

    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    projCoords = projCoords * 0.5 + 0.5;

    if (projCoords.z > 1.0 || projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0) {
        return 0.0;
    }

    vec3 L = normalize(-lightDir);
    float cosTheta = clamp(dot(normal, L), 0.0, 1.0);
    float bias = max(0.0016 * sqrt(max(1.0 - cosTheta * cosTheta, 0.0)) / max(cosTheta, 0.15), 0.00045);

    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0));

    if (uShadowQuality == 1) {
        // Lightweight Mobile PCF 3x3
        float shadow3 = 0.0;
        for (int x = -1; x <= 1; ++x) {
            for (int y = -1; y <= 1; ++y) {
                float d = texture(uShadowMap, projCoords.xy + vec2(float(x), float(y)) * texelSize * 1.1).r;
                shadow3 += (projCoords.z - bias > d) ? 1.0 : 0.0;
            }
        }
        return shadow3 / 9.0;
    }

    // Full PC PCF 5x5 + Poisson 16-tap rotated filter
    float shadowPCF = 0.0;
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            vec2 offset = vec2(float(x), float(y)) * texelSize * 1.15;
            float pcfDepth = texture(uShadowMap, projCoords.xy + offset).r;
            shadowPCF += (projCoords.z - bias > pcfDepth) ? 1.0 : 0.0;
        }
    }
    shadowPCF /= 25.0;

    float angle = fract(sin(dot(worldPos.xz, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
    float s = sin(angle), c = cos(angle);
    mat2 rot = mat2(c, -s, s, c);

    float shadowPoisson = 0.0;
    float filterRadius = 2.1;
    for (int i = 0; i < 16; ++i) {
        vec2 sampleUV = projCoords.xy + (rot * kPoissonDisk[i]) * texelSize * filterRadius;
        float d = texture(uShadowMap, sampleUV).r;
        shadowPoisson += (projCoords.z - bias > d) ? 1.0 : 0.0;
    }
    shadowPoisson /= 16.0;

    return mix(shadowPCF, shadowPoisson, 0.45);
}

vec3 ApplyAnalyticalInfiniteGrid(vec3 baseAlbedo, vec3 worldPos, float distToCam) {
    vec2 coord1 = worldPos.xz;
    vec2 coord4 = worldPos.xz * 0.25;
    vec2 deriv1 = fwidth(coord1);
    vec2 deriv4 = fwidth(coord4);

    vec2 grid1 = abs(fract(coord1 - 0.5) - 0.5) / max(deriv1, vec2(1e-5));
    vec2 grid4 = abs(fract(coord4 - 0.5) - 0.5) / max(deriv4, vec2(1e-5));

    float line1 = 1.0 - min(min(grid1.x, grid1.y), 1.0);
    float line4 = 1.0 - min(min(grid4.x, grid4.y), 1.0);

    float fade1 = exp(-distToCam * 0.042);
    float fade4 = exp(-distToCam * 0.012);

    vec3 col = mix(baseAlbedo, vec3(0.18, 0.19, 0.21), line1 * 0.35 * fade1);
    col = mix(col, vec3(0.08, 0.09, 0.11), line4 * 0.65 * fade4);

    float axisZ = 1.0 - min(abs(worldPos.z) / max(deriv1.y * 1.7, 1e-4), 1.0);
    float axisX = 1.0 - min(abs(worldPos.x) / max(deriv1.x * 1.7, 1e-4), 1.0);
    col = mix(col, vec3(0.79, 0.29, 0.29), axisZ * 0.80 * fade4);
    col = mix(col, vec3(0.29, 0.51, 0.79), axisX * 0.80 * fade4);
    return col;
}

vec3 ACESFilmic(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(-uLightDir);
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 H = normalize(L + V);

    float distToCam = length(uCameraPos - vWorldPos);
    vec3 albedo = pow(clamp(uBaseColor, vec3(0.0), vec3(1.0)), vec3(2.2));

    if (uIsBaseplate == 1 && uShowGrid == 1) {
        albedo = ApplyAnalyticalInfiniteGrid(albedo, vWorldPos, distToCam);
    }

    float ndotl  = max(dot(N, L), 0.0);
    float shadow = ComputeDeepSoftShadow(vFragPosLightSpace, N, uLightDir, vWorldPos);

    float heightAboveFloor = max(vWorldPos.y, 0.0);
    float contactAO = (uIsBaseplate == 1 || uBackdropMode == 2)
        ? 1.0
        : mix(0.32, 1.0, smoothstep(0.0, 1.1, heightAboveFloor));
    float normalHemisphereAO = 0.55 + 0.45 * clamp(N.y, -1.0, 1.0);
    float totalAO = contactAO * normalHemisphereAO;

    float brightScale = clamp(uLightBrightness * 0.5, 0.15, 3.0);
    float ambientStrength = (uBackdropMode == 2) ? 0.42 : 0.125;
    vec3 ambientTint = (uBackdropMode == 1) ? vec3(0.84, 0.86, 0.90) : vec3(0.75, 0.84, 0.98);
    vec3 ambientLight = ambientTint * ambientStrength * totalAO;

    float shadowVisibility = 1.0 - shadow * 0.88;
    vec3 directSunLight = uLightTint * brightScale * ndotl * shadowVisibility;

    float rough = clamp(uRoughness, 0.04, 1.0);
    float specPower = mix(128.0, 8.0, rough * rough);
    float specStrength = mix(0.45, 0.03, rough);
    if (uIsBaseplate == 1) specStrength *= 0.45;
    float spec = pow(max(dot(N, H), 0.0), specPower) * specStrength * shadowVisibility * brightScale;

    vec3 hdrColor = albedo * (ambientLight + directSunLight) + vec3(spec);

    if (uIsSelected == 1) {
        float rim = pow(1.0 - max(dot(N, V), 0.0), 2.2);
        hdrColor += vec3(0.78, 0.78, 0.82) * (rim * 0.75 + 0.06);
    }

    if (uBackdropMode == 0 && uEnableACES == 1) {
        float fogFactor = clamp(1.0 - exp(-max(distToCam - 22.0, 0.0) * 0.0035), 0.0, 0.65);
        vec3 horizonFogLinear = pow(vec3(0.52, 0.63, 0.78), vec3(2.2));
        hdrColor = mix(hdrColor, horizonFogLinear, fogFactor);
    } else if (uBackdropMode == 1) {
        float fogFactor = clamp(1.0 - exp(-max(distToCam - 28.0, 0.0) * 0.008), 0.0, 0.75);
        vec3 studioFog = pow(vec3(0.055, 0.055, 0.062), vec3(2.2));
        hdrColor = mix(hdrColor, studioFog, fogFactor);
    }

    vec3 mapped;
    if (uEnableACES == 1) {
        mapped = ACESFilmic(hdrColor * 0.88);
    } else {
        // Lightweight Reinhard curve for Mobile preset
        vec3 scaled = hdrColor * 0.92;
        mapped = scaled / (scaled + vec3(1.0));
    }
    vec3 srgb = pow(clamp(mapped, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(srgb, 1.0);
})";
}

std::string ShadowRenderer::GetAtmosphericSkyboxVertexGLSL() {
    return R"(#version 330 core
layout(location = 0) in vec2 aNDC;
out vec2 vNDC;
void main() {
    vNDC = aNDC;
    gl_Position = vec4(aNDC, 0.9999, 1.0);
})";
}

std::string ShadowRenderer::GetAtmosphericSkyboxFragmentGLSL() {
    return R"(#version 330 core
in vec2 vNDC;
uniform vec3  uCamForward;
uniform vec3  uCamRight;
uniform vec3  uCamUp;
uniform float uAspect;
uniform float uFovDegrees;
uniform vec3  uLightDir;
uniform int   uBackdropMode; // 0 = Skybox, 1 = Studio dark cyclorama, 2 = 2D dark grid canvas
out vec4 FragColor;

vec3 ACESFilmic(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    if (uBackdropMode == 1) {
        // Clean neutral dark studio backdrop (no color tint)
        float v = clamp(vNDC.y * 0.5 + 0.5, 0.0, 1.0);
        vec3 bottomCol = vec3(0.035, 0.035, 0.038);
        vec3 topCol    = vec3(0.072, 0.072, 0.078);
        FragColor = vec4(mix(bottomCol, topCol, v), 1.0);
        return;
    }

    if (uBackdropMode == 2) {
        FragColor = vec4(0.032, 0.032, 0.035, 1.0);
        return;
    }

    float tanHalfFov = tan(radians(clamp(uFovDegrees, 15.0, 110.0)) * 0.5);
    vec3 rayDir = normalize(uCamForward + uCamRight * (vNDC.x * uAspect * tanHalfFov) + uCamUp * (vNDC.y * tanHalfFov));
    vec3 sunDir = normalize(-uLightDir);

    float zenith = clamp(rayDir.y, 0.0, 1.0);
    vec3 horizonCol = vec3(0.46, 0.58, 0.76);
    vec3 zenithCol  = vec3(0.07, 0.18, 0.42);
    vec3 groundCol  = vec3(0.12, 0.13, 0.16);

    vec3 sky = (rayDir.y >= 0.0)
        ? mix(horizonCol, zenithCol, pow(zenith, 0.62))
        : mix(horizonCol, groundCol, clamp(-rayDir.y * 5.0, 0.0, 1.0));

    float sunDot = max(dot(rayDir, sunDir), 0.0);
    sky += vec3(0.95, 0.75, 0.48) * pow(sunDot, 24.0) * 0.28;
    if (sunDot > 0.9988) {
        sky += vec3(2.2, 2.0, 1.7);
    }

    sky = ACESFilmic(sky * 0.92);
    FragColor = vec4(pow(sky, vec3(1.0 / 2.2)), 1.0);
})";
}

std::string ShadowRenderer::GetGrid2DVertexGLSL() {
    return R"(#version 330 core
layout(location = 0) in vec2 aNDC;
out vec2 vNDC;
void main() {
    vNDC = aNDC;
    gl_Position = vec4(aNDC, 0.9995, 1.0);
})";
}

std::string ShadowRenderer::GetGrid2DFragmentGLSL() {
    return R"(#version 330 core
in vec2 vNDC;
uniform vec3  uCamPos;
uniform float uOrthoHalfH;
uniform float uAspect;
uniform float uGridStep;
out vec4 FragColor;

void main() {
    float halfW = uOrthoHalfH * uAspect;
    vec2 worldXY = vec2(uCamPos.x + vNDC.x * halfW, uCamPos.y + vNDC.y * uOrthoHalfH);

    float stepSize = max(uGridStep, 0.25);
    vec2 coord1 = worldXY / stepSize;
    vec2 coord4 = worldXY / (stepSize * 4.0);
    vec2 d1 = max(fwidth(coord1), vec2(1e-5));
    vec2 d4 = max(fwidth(coord4), vec2(1e-5));

    vec2 g1 = abs(fract(coord1 - 0.5) - 0.5) / d1;
    vec2 g4 = abs(fract(coord4 - 0.5) - 0.5) / d4;

    float l1 = 1.0 - min(min(g1.x, g1.y), 1.0);
    float l4 = 1.0 - min(min(g4.x, g4.y), 1.0);

    vec3 col = vec3(0.032, 0.032, 0.035);
    col = mix(col, vec3(0.085, 0.085, 0.092), l1 * 0.55);
    col = mix(col, vec3(0.145, 0.145, 0.155), l4 * 0.80);

    float axisX = 1.0 - min(abs(worldXY.y) / max(fwidth(worldXY.y) * 1.5, 1e-4), 1.0);
    float axisY = 1.0 - min(abs(worldXY.x) / max(fwidth(worldXY.x) * 1.5, 1e-4), 1.0);
    col = mix(col, vec3(0.79, 0.29, 0.29), axisX * 0.72);
    col = mix(col, vec3(0.31, 0.64, 0.41), axisY * 0.72);

    FragColor = vec4(col, 1.0);
})";
}

} // namespace SpaceEngine::Graphics
