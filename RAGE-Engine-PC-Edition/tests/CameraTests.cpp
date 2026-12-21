#include "render/Camera.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
namespace {
void require(bool condition,const char* message){
 if(!condition){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
}
int main(){
 using rage::Camera;
 require(std::abs(Camera::focusDistanceForRadius(1.0F)-2.25F)<0.001F,
         "Unit-sized mesh should have a predictable framing distance.");
 require(Camera::focusDistanceForRadius(10.0F)>Camera::focusDistanceForRadius(1.0F),
         "Larger meshes should receive a larger focus distance.");
 require(Camera::focusDistanceForRadius(100000.0F)<=500.0F,
         "Focus distance must remain bounded.");
 require(Camera::minimumOrbitDistanceForRadius(1.0F)>1.1F,
         "Orbit zoom must remain outside a unit mesh bounding sphere.");
 require(Camera::minimumOrbitDistanceForRadius(10.0F)>=11.5F,
         "Large selected meshes must not allow the camera to zoom inside their bounds.");
 require(Camera::minimumOrbitDistanceForRadius(10000.0F)<=500.0F,
         "Orbit minimum must remain bounded for huge imports.");
 require(std::isfinite(Camera::focusDistanceForRadius(std::numeric_limits<float>::quiet_NaN())),
         "Non-finite radius must not poison camera framing.");
 std::cout<<"PASS: camera focus and zoom constraints\n";
 return 0;
}
