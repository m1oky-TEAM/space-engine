// File: assets/shaders/baseplate.frag
#version 330 core

in vec3 vWorldPos;
in vec3 vNormal;
in vec4 vFragPosLightSpace;

uniform vec3 uCameraPos;
uniform vec3 uLightDir;      // normalize(vec3(-0.3, -1.0, -0.4))
uniform vec3 uBaseColor;
uniform int  uIsBaseplate;   // 1 = Baseplate с аналитической сеткой, 0 = 3D-объект
uniform int  uIsSelected;    // 1 = Выделенный объект
uniform sampler2D uShadowMap;

out vec4 FragColor;

// Мягкие тени Percentage Closer Filtering (PCF 5x5) на карте 2048x2048
float ComputePCFShadow(vec4 fragPosLightSpace, vec3 normal, vec3 lightDir) {
    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    projCoords = projCoords * 0.5 + 0.5;

    if (projCoords.z > 1.0 || projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0) {
        return 0.0;
    }

    float bias = max(0.0018 * (1.0 - dot(normal, -lightDir)), 0.0005);
    float shadow = 0.0;
    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0));

    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            float pcfDepth = texture(uShadowMap, projCoords.xy + vec2(x, y) * texelSize).r;
            shadow += (projCoords.z - bias > pcfDepth) ? 1.0 : 0.0;
        }
    }
    return shadow / 25.0;
}

// Аналитическая антиалиасированная сетка через аппаратные производные fwidth() (без муара на горизонте)
vec3 ApplyAnalyticalInfiniteGrid(vec3 baseAlbedo, vec3 worldPos, float distToCam) {
    vec2 coord1 = worldPos.xz;          // Мелкая сетка 1x1 Stud
    vec2 coord8 = worldPos.xz * 0.125;  // Крупная сетка 8x8 Studs

    vec2 deriv1 = fwidth(coord1);
    vec2 deriv8 = fwidth(coord8);

    vec2 grid1 = abs(fract(coord1 - 0.5) - 0.5) / max(deriv1, vec2(1e-5));
    vec2 grid8 = abs(fract(coord8 - 0.5) - 0.5) / max(deriv8, vec2(1e-5));

    float line1 = 1.0 - min(min(grid1.x, grid1.y), 1.0);
    float line8 = 1.0 - min(min(grid8.x, grid8.y), 1.0);

    // Плавный мип-фейд (Anisotropic Distance Attenuation)
    float fade1 = exp(-distToCam * 0.035);
    float fade8 = exp(-distToCam * 0.009);

    vec3 col = mix(baseAlbedo, vec3(0.24, 0.25, 0.27), line1 * 0.28 * fade1);
    col = mix(col, vec3(0.11, 0.12, 0.14), line8 * 0.55 * fade8);

    // Главные координатные оси X (красная) и Z (синяя)
    float axisZ = 1.0 - min(abs(worldPos.z) / max(deriv1.y * 1.6, 1e-4), 1.0);
    float axisX = 1.0 - min(abs(worldPos.x) / max(deriv1.x * 1.6, 1e-4), 1.0);
    col = mix(col, vec3(0.88, 0.22, 0.24), axisZ * 0.75 * fade8);
    col = mix(col, vec3(0.16, 0.52, 0.94), axisX * 0.75 * fade8);

    return col;
}

// Затенение стыков и углов (Ambient Occlusion у поверхности пола и граней)
float ComputeContactAO(vec3 worldPos, vec3 normal) {
    float groundProximity = clamp(worldPos.y * 0.65, 0.0, 1.0);
    float hemisphereAO = 0.5 + 0.5 * normal.y;
    float contactFactor = (uIsBaseplate == 1) ? 1.0 : mix(0.55, 1.0, groundProximity);
    return clamp(hemisphereAO * 0.35 + 0.65, 0.4, 1.0) * contactFactor;
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(-uLightDir);
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 H = normalize(L + V);

    float distToCam = length(uCameraPos - vWorldPos);
    vec3 albedo = uBaseColor;

    if (uIsBaseplate == 1) {
        albedo = ApplyAnalyticalInfiniteGrid(albedo, vWorldPos, distToCam);
    }

    // Освещение Блинна-Фонга / PBR + Мягкие тени + Контактный SSAO
    float ndotl = max(dot(N, L), 0.0);
    float spec  = pow(max(dot(N, H), 0.0), (uIsBaseplate == 1) ? 24.0 : 48.0) * 0.25;
    float shadow = ComputePCFShadow(vFragPosLightSpace, N, uLightDir);
    float ao = ComputeContactAO(vWorldPos, N);

    vec3 skyAmbient = mix(vec3(0.32, 0.35, 0.40), vec3(0.45, 0.54, 0.68), 0.5 + 0.5 * N.y) * ao;
    vec3 sunLight   = vec3(1.02, 0.98, 0.92) * ndotl * (1.0 - shadow * 0.72);

    vec3 color = albedo * (skyAmbient + sunLight) + vec3(spec * (1.0 - shadow));

    // Подсветка выделенного объекта
    if (uIsSelected == 1) {
        float rim = pow(1.0 - max(dot(N, V), 0.0), 2.5);
        color = mix(color, vec3(0.05, 0.65, 1.0), rim * 0.75 + 0.12);
    }

    // Атмосферная дымка горизонта (согласованная со скайбоксом Рэлея/Ми)
    float fogFactor = clamp(1.0 - exp(-distToCam * 0.0042), 0.0, 1.0);
    vec3 horizonSky = vec3(0.68, 0.78, 0.92);
    color = mix(color, horizonSky, fogFactor);

    // Тонмаппинг и гамма-коррекция
    color = color / (color + vec3(1.0));
    color = pow(color, vec3(1.0 / 2.2));

    FragColor = vec4(color, 1.0);
}