#include "scene/PrimitiveMeshes.hpp"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>
int main() {
  using namespace rage;
  const std::vector<PrimitiveType> types{PrimitiveType::Cube,PrimitiveType::Plane,
    PrimitiveType::UvSphere,PrimitiveType::Cylinder,PrimitiveType::Cone,PrimitiveType::Torus};
  for(const auto type:types) {
    const auto mesh=createPrimitiveGeometry(type);
    if(!mesh || mesh->vertices.empty() || mesh->indices.empty() || mesh->indices.size()%3U!=0U) {
      std::cerr<<"Primitive has no valid triangle geometry: "<<primitiveName(type)<<"\n";return 1;
    }
    for(const auto index:mesh->indices) if(index>=mesh->vertices.size()) {
      std::cerr<<"Primitive index out of range: "<<primitiveName(type)<<"\n";return 2;
    }
    for(const auto& vertex:mesh->vertices) {
      if(!std::isfinite(vertex.position.x)||!std::isfinite(vertex.position.y)||
         !std::isfinite(vertex.position.z)||!std::isfinite(vertex.normal.x)||
         !std::isfinite(vertex.normal.y)||!std::isfinite(vertex.normal.z)) {
        std::cerr<<"Primitive contains non-finite vertex data: "<<primitiveName(type)<<"\n";return 3;
      }
    }
    if(mesh->boundsMin.x>mesh->boundsMax.x||mesh->boundsMin.y>mesh->boundsMax.y||
       mesh->boundsMin.z>mesh->boundsMax.z) return 4;
  }
  return 0;
}
