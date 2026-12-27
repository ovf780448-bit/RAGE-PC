#version 450

layout(location = 0) in vec3 worldPosition;

layout(push_constant) uniform PointShadowTransform {
  mat4 lightViewProjection;
  vec4 lightPositionFar;
} pointShadow;

void main() {
  float farPlane = max(pointShadow.lightPositionFar.w, 0.001);
  float radialDistance = length(worldPosition - pointShadow.lightPositionFar.xyz);
  gl_FragDepth = clamp(radialDistance / farPlane, 0.0, 1.0);
}
