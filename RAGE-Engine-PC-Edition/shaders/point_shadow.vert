#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 0) out vec3 worldPosition;

layout(set = 0, binding = 0, std140) uniform DrawData {
  mat4 model;
} drawData;

layout(push_constant) uniform PointShadowTransform {
  mat4 lightViewProjection;
  vec4 lightPositionFar;
} pointShadow;

void main() {
  vec4 world = drawData.model * vec4(inPosition, 1.0);
  worldPosition = world.xyz;
  gl_Position = pointShadow.lightViewProjection * world;
}
