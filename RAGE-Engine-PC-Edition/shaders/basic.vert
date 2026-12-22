#version 450
layout(location=0) in vec3 inPosition;
layout(location=1) in vec3 inColor;
layout(location=2) in vec3 inNormal;
layout(location=3) in vec2 inTexCoord;
layout(location=4) in vec4 inTangent;
layout(location=0) out vec3 vertexColor;
layout(location=1) out vec3 worldNormal;
layout(location=2) out vec3 worldPosition;
layout(location=3) out vec4 shadowPosition0;
layout(location=4) out vec4 shadowPosition1;
layout(location=5) out vec4 shadowPosition2;
layout(location=6) out vec2 texCoord;
layout(location=7) out vec4 worldTangent;
layout(location=8) out vec4 shadowPosition3;
struct LocalLightData {
  vec4 positionRange;
  vec4 colorIntensity;
  vec4 directionOuterCos;
  vec4 typeInnerCos;
};
layout(set=0,binding=0,std140) uniform DrawData {
  mat4 model; vec4 baseColor; vec4 materialParams; vec4 emissiveData;
  vec4 lightDirectionIntensity; vec4 lightColor; vec4 cameraPosition; vec4 cameraForward;
  mat4 lightViewProjection[4]; vec4 shadowCascadeSplits; vec4 shadowCascadeTexelWorldSize;
  vec4 shadowSettings; vec4 surfaceParams;
  vec4 shadowFilterSettings; vec4 shadowQualitySettings;
  vec4 environmentSettings; // IBL intensity, environment Y rotation in radians
  vec4 localLightSettings;
  LocalLightData localLights[16];
  mat4 localSpotShadowViewProjection[4];
  mat4 localPointShadowViewProjection[12];
} drawData;
layout(push_constant) uniform TransformBlock { mat4 modelViewProjection; } transformData;
void main() {
  vec4 world=drawData.model*vec4(inPosition,1.0);
  gl_Position=transformData.modelViewProjection*vec4(inPosition,1.0);
  vertexColor=inColor;
  mat3 model3=mat3(drawData.model);
  vec3 normal=normalize(transpose(inverse(model3))*inNormal);
  vec3 tangent=model3*inTangent.xyz;
  tangent-=normal*dot(normal,tangent);
  float len2=dot(tangent,tangent);
  if(len2>1.0e-8) tangent*=inversesqrt(len2);
  else tangent=normalize(cross(abs(normal.y)<0.99?vec3(0,1,0):vec3(1,0,0),normal));
  worldNormal=normal;
  worldTangent=vec4(tangent,inTangent.w*(determinant(model3)<0.0?-1.0:1.0));
  worldPosition=world.xyz; texCoord=inTexCoord;
  shadowPosition0=drawData.lightViewProjection[0]*world;
  shadowPosition1=drawData.lightViewProjection[1]*world;
  shadowPosition2=drawData.lightViewProjection[2]*world;
  shadowPosition3=drawData.lightViewProjection[3]*world;
}
