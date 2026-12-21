#pragma once
#include "scene/Scene.hpp"
#include <string_view>
namespace rage {
enum class PrimitiveType { Cube, Plane, UvSphere, Cylinder, Cone, Torus };
[[nodiscard]] std::shared_ptr<MeshGeometry> createPrimitiveGeometry(PrimitiveType type);
[[nodiscard]] const char* primitiveName(PrimitiveType type) noexcept;
}
