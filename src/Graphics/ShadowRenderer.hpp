// File: src/Graphics/ShadowRenderer.hpp
#pragma once

#include "ShadowMap.hpp"
#include <string>

namespace SpaceEngine::Graphics {

class ShadowRenderer {
public:
    static std::string GetLitSceneVertexShaderGLSL();
    static std::string GetLitSceneFragmentShaderGLSL();
    static std::string GetAtmosphericSkyboxVertexGLSL();
    static std::string GetAtmosphericSkyboxFragmentGLSL();
    static std::string GetGrid2DVertexGLSL();
    static std::string GetGrid2DFragmentGLSL();

    // Model matrix from Position, Euler Rotation (degrees), and Scale
    static Mat4 MakeTransformMatrix(const Vec3& position, const Vec3& eulerDegrees, const Vec3& scale);
};

} // namespace SpaceEngine::Graphics
