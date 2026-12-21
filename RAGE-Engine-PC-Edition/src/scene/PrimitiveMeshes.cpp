#include "scene/PrimitiveMeshes.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/geometric.hpp>
namespace rage {
namespace {
constexpr float kPi=3.14159265358979323846F;
void addTriangle(MeshGeometry& g, glm::vec3 a, glm::vec3 b, glm::vec3 c,
                 glm::vec2 ua={0,0},glm::vec2 ub={1,0},glm::vec2 uc={1,1}) {
  glm::vec3 n=glm::normalize(glm::cross(b-a,c-a));
  if(!std::isfinite(n.x)) n={0,1,0};
  const auto base=static_cast<std::uint32_t>(g.vertices.size());
  const std::array<glm::vec3,3> positions{a,b,c};
  const std::array<glm::vec2,3> uvs{ua,ub,uc};
  for(std::size_t i=0;i<positions.size();++i)
    g.vertices.push_back({positions[i],{0.78F,0.80F,0.86F},n,uvs[i],{1,0,0,1}});
  g.indices.insert(g.indices.end(),{base,base+1U,base+2U});
}
void addQuad(MeshGeometry& g,glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d) {
  addTriangle(g,a,b,c,{0,0},{1,0},{1,1});
  addTriangle(g,a,c,d,{0,0},{1,1},{0,1});
}
void finish(MeshGeometry& g) {
  if(g.vertices.empty()) return;
  g.boundsMin=glm::vec3(1e30F);g.boundsMax=glm::vec3(-1e30F);
  for(const auto& v:g.vertices){g.boundsMin=glm::min(g.boundsMin,v.position);g.boundsMax=glm::max(g.boundsMax,v.position);}
}
}
const char* primitiveName(PrimitiveType t) noexcept {
 switch(t){case PrimitiveType::Cube:return "Cube";case PrimitiveType::Plane:return "Plane";
 case PrimitiveType::UvSphere:return "UV Sphere";case PrimitiveType::Cylinder:return "Cylinder";
 case PrimitiveType::Cone:return "Cone";case PrimitiveType::Torus:return "Torus";} return "Primitive";
}
std::shared_ptr<MeshGeometry> createPrimitiveGeometry(PrimitiveType type) {
 auto g=std::make_shared<MeshGeometry>();
 if(type==PrimitiveType::Cube){
  const glm::vec3 p[8]={{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
  const int f[6][4]={{4,5,6,7},{1,0,3,2},{0,4,7,3},{5,1,2,6},{3,7,6,2},{0,1,5,4}};
  for(const auto& face:f)addQuad(*g,p[face[0]],p[face[1]],p[face[2]],p[face[3]]);
 } else if(type==PrimitiveType::Plane) {
  addQuad(*g,{-1,0,-1},{-1,0,1},{1,0,1},{1,0,-1});
 } else if(type==PrimitiveType::UvSphere) {
  constexpr int rings=20,sectors=32;
  for(int y=0;y<rings;++y)for(int x=0;x<sectors;++x){
   auto point=[](int iy,int ix){float v=float(iy)/rings,u=float(ix)/sectors,phi=v*kPi,theta=u*2*kPi;return glm::vec3(std::sin(phi)*std::cos(theta),std::cos(phi),std::sin(phi)*std::sin(theta));};
   glm::vec3 a=point(y,x),b=point(y,x+1),c=point(y+1,x+1),d=point(y+1,x);
   addTriangle(*g,a,c,b,{float(x)/sectors,float(y)/rings},{float(x+1)/sectors,float(y+1)/rings},{float(x+1)/sectors,float(y)/rings});
   addTriangle(*g,a,d,c,{float(x)/sectors,float(y)/rings},{float(x)/sectors,float(y+1)/rings},{float(x+1)/sectors,float(y+1)/rings});
  }
 } else if(type==PrimitiveType::Cylinder || type==PrimitiveType::Cone) {
  constexpr int sides=32;
  for(int i=0;i<sides;++i){
   float a=float(i)*2*kPi/sides,b=float(i+1)*2*kPi/sides;
   glm::vec3 p0{std::cos(a),-1,std::sin(a)},p1{std::cos(b),-1,std::sin(b)};
   glm::vec3 q0{std::cos(a),1,std::sin(a)},q1{std::cos(b),1,std::sin(b)};
   if(type==PrimitiveType::Cylinder){addQuad(*g,p0,p1,q1,q0);addTriangle(*g,{0,-1,0},p1,p0);addTriangle(*g,{0,1,0},q0,q1);}
   else {addTriangle(*g,p0,p1,{0,1,0});addTriangle(*g,{0,-1,0},p1,p0);}
  }
 } else if(type==PrimitiveType::Torus) {
  constexpr int major=32,minor=12;constexpr float outer=0.72F,tube=0.28F;
  auto point=[](int u,int v){float a=float(u)*2*kPi/major,b=float(v)*2*kPi/minor;float r=outer+tube*std::cos(b);return glm::vec3(r*std::cos(a),tube*std::sin(b),r*std::sin(a));};
  for(int u=0;u<major;++u)for(int v=0;v<minor;++v){auto a=point(u,v),b=point(u+1,v),c=point(u+1,v+1),d=point(u,v+1);addTriangle(*g,a,b,c);addTriangle(*g,a,c,d);}
 }
 finish(*g);return g;
}
}
