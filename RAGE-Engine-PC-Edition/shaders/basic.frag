#version 450
layout(location=0) in vec3 vertexColor;
layout(location=1) in vec3 worldNormal;
layout(location=2) in vec3 worldPosition;
layout(location=3) in vec4 shadowPosition0;
layout(location=4) in vec4 shadowPosition1;
layout(location=5) in vec4 shadowPosition2;
layout(location=6) in vec2 texCoord;
layout(location=7) in vec4 worldTangent;
layout(location=8) in vec4 shadowPosition3;
layout(location=0) out vec4 outColor;
layout(location=1) out vec4 outNormalRoughness;
layout(location=2) out vec4 outAlbedoMetallic;
layout(set=0,binding=0,std140) uniform DrawData {
  mat4 model; vec4 baseColor; vec4 materialParams; vec4 emissiveData;
  vec4 lightDirectionIntensity; vec4 lightColor; vec4 cameraPosition; vec4 cameraForward;
  mat4 lightViewProjection[4]; vec4 shadowCascadeSplits; vec4 shadowCascadeTexelWorldSize;
  vec4 shadowSettings; vec4 surfaceParams;
  vec4 shadowFilterSettings; vec4 shadowQualitySettings;
  vec4 pointLightPositionRange[4];
  vec4 pointLightColorIntensity[4];
  vec4 pointLightShadowSettings[4];
  vec4 pointLightInfo;
  vec4 spotLightPositionRange[4];
  vec4 spotLightDirectionInnerCos[4];
  vec4 spotLightColorIntensity[4];
  vec4 spotLightConeSettings[4];
  vec4 spotLightInfo;
} drawData;
layout(set=0,binding=1) uniform sampler2DArray directionalShadowMap;
layout(set=0,binding=2) uniform sampler2D baseColorMap;
layout(set=0,binding=3) uniform sampler2D normalMap;
layout(set=0,binding=4) uniform sampler2D metallicRoughnessMap;
layout(set=0,binding=5) uniform sampler2D occlusionMap;
layout(set=0,binding=6) uniform sampler2D emissiveMap;
layout(set=0,binding=7) uniform samplerCube environmentMap;
layout(set=0,binding=8) uniform samplerCube irradianceMap;
layout(set=0,binding=9) uniform samplerCube prefilteredEnvironmentMap;
layout(set=0,binding=10) uniform sampler2D brdfIntegrationLut;
layout(set=0,binding=11) uniform sampler2DArray pointShadowMap;
const float PI=3.14159265359;
float distributionGGX(vec3 n,vec3 h,float r){float a=r*r;float a2=a*a;float nh=max(dot(n,h),0.0);float d=nh*nh*(a2-1.0)+1.0;return a2/max(PI*d*d,0.0001);}
float geometrySchlickGGX(float nv,float r){float k=(r+1.0)*(r+1.0)/8.0;return nv/max(nv*(1.0-k)+k,0.0001);}
vec3 fresnelSchlick(float c,vec3 f0){return f0+(1.0-f0)*pow(clamp(1.0-c,0.0,1.0),5.0);}
vec3 fresnelSchlickRoughness(float nDotV,vec3 f0,float roughness){
  return f0+(max(vec3(1.0-roughness),f0)-f0)*pow(clamp(1.0-nDotV,0.0,1.0),5.0);
}
const vec2 SHADOW_POISSON[32] = vec2[](
  vec2(-0.613, 0.617), vec2(0.170, -0.040), vec2(-0.299, -0.791), vec2(0.645, 0.493),
  vec2(-0.651, -0.261), vec2(0.421, -0.741), vec2(0.873, -0.151), vec2(-0.105, 0.965),
  vec2(-0.959, 0.111), vec2(0.075, -0.412), vec2(0.512, 0.823), vec2(-0.384, 0.315),
  vec2(0.945, 0.276), vec2(-0.817, -0.589), vec2(0.292, 0.178), vec2(-0.053, -0.982),
  vec2(-0.446, -0.104), vec2(0.685, -0.512), vec2(0.238, 0.932), vec2(-0.775, 0.721),
  vec2(0.994, -0.621), vec2(-0.211, -0.523), vec2(0.559, 0.035), vec2(-0.921, -0.322),
  vec2(0.355, -0.955), vec2(0.038, 0.547), vec2(0.761, 0.704), vec2(-0.497, 0.879),
  vec2(-0.134, 0.203), vec2(0.829, -0.892), vec2(-0.992, 0.873), vec2(0.483, -0.213)
);

float compareShadowDepth(vec2 uv, float receiverDepth, float depthBias, float layer){
  float storedDepth=texture(directionalShadowMap,vec3(uv,layer)).r;
  return receiverDepth-depthBias>storedDepth?1.0:0.0;
}

float samplePcf(vec2 uv,float receiverDepth,float depthBias,float layer,
                vec2 texel,float radius,int sampleCount){
  float shadow=0.0;
  float totalWeight=0.0;
  int count=clamp(sampleCount,4,32);
  for(int i=0;i<32;++i){
    if(i>=count)break;
    float ring=length(SHADOW_POISSON[i]);
    float weight=1.0-smoothstep(0.75,1.0,ring)*0.25;
    shadow+=compareShadowDepth(uv+SHADOW_POISSON[i]*texel*radius,
                               receiverDepth,depthBias,layer)*weight;
    totalWeight+=weight;
  }
  return shadow/max(totalWeight,0.0001);
}

float sampleCascadeShadow(vec4 p,vec3 n,vec3 l,float layer){
  if(p.w<=0.0)return 0.0;
  vec3 q=p.xyz/p.w;
  vec2 uv=q.xy*0.5+0.5;
  if(q.z<=0.0||q.z>=1.0||uv.x<=0.0||uv.x>=1.0||uv.y<=0.0||uv.y>=1.0)return 0.0;

  float ndotl=max(dot(n,l),0.0);
  float depthBias=drawData.shadowSettings.y*(1.0+2.0*(1.0-ndotl));
  vec2 texel=1.0/vec2(textureSize(directionalShadowMap,0).xy);
  int filterMode=int(drawData.shadowFilterSettings.x+0.5);
  float pcfRadius=clamp(drawData.shadowFilterSettings.y,0.0,3.0);
  float lightSize=clamp(drawData.shadowFilterSettings.z,0.5,16.0);

  if(filterMode==0){
    return compareShadowDepth(uv,q.z,depthBias,layer);
  }
  if(filterMode==1){
    // A configurable Poisson PCF kernel avoids the fixed, visibly square 3x3 pattern.
    return samplePcf(uv,q.z,depthBias,layer,texel,max(pcfRadius,0.5),
                     int(drawData.shadowQualitySettings.x+0.5));
  }

  // PCSS blocker search. All comparisons remain manual so the pipeline does not
  // depend on optional hardware depth-comparison filtering support.
  int blockerSamples=clamp(int(drawData.shadowFilterSettings.w+0.5),4,32);
  float blockerDepthSum=0.0;
  float blockerCount=0.0;
  float searchRadius=lightSize;
  for(int i=0;i<32;++i){
    if(i>=blockerSamples)break;
    vec2 blockerUv=uv+SHADOW_POISSON[i]*texel*searchRadius;
    float blockerDepth=texture(directionalShadowMap,vec3(blockerUv,layer)).r;
    if(blockerDepth<q.z-depthBias){
      blockerDepthSum+=blockerDepth;
      blockerCount+=1.0;
    }
  }
  if(blockerCount<0.5)return 0.0;
  float averageBlockerDepth=blockerDepthSum/blockerCount;
  float penumbraRatio=max(q.z-averageBlockerDepth,0.0)/max(averageBlockerDepth,0.0001);
  float filterRadius=clamp(lightSize*penumbraRatio,0.75,lightSize*8.0);
  return samplePcf(uv,q.z,depthBias,layer,texel,filterRadius,
                   int(drawData.shadowQualitySettings.x+0.5));
}
float sampleShadowForCascade(int cascade,vec3 n,vec3 l){
  float texelWorldSize=drawData.shadowCascadeTexelWorldSize[cascade];
  vec3 receiverPosition=worldPosition+n*(texelWorldSize*drawData.shadowSettings.z);
  vec4 projected=drawData.lightViewProjection[cascade]*vec4(receiverPosition,1.0);
  return sampleCascadeShadow(projected,n,l,float(cascade));
}
float cameraShadowDepth(){
  return max(dot(worldPosition-drawData.cameraPosition.xyz,
                 normalize(drawData.cameraForward.xyz)),0.0);
}

int shadowCascadeForDepth(float depth){
  for(int cascade=0;cascade<4;++cascade){
    if(depth<=drawData.shadowCascadeSplits[cascade])return cascade;
  }
  return -1;
}

float calculateDirectionalShadow(vec3 n,vec3 l){
  if(drawData.cameraForward.w<0.5||drawData.lightColor.a<0.5)return 0.0;
  float depth=cameraShadowDepth();
  float blendFraction=clamp(drawData.shadowSettings.x,0.0,0.25);
  float previousSplit=0.1;
  for(int cascade=0;cascade<4;++cascade){
    float split=drawData.shadowCascadeSplits[cascade];
    if(depth<=split){
      float current=sampleShadowForCascade(cascade,n,l);
      float blendStart=split-(split-previousSplit)*blendFraction;
      if(blendFraction>0.0001&&depth>blendStart){
        float blend=smoothstep(blendStart,split,depth);
        if(cascade<3){
          float next=sampleShadowForCascade(cascade+1,n,l);
          return mix(current,next,blend);
        }
        // Fade the final cascade out at the configured shadow distance rather
        // than exposing a hard cutoff at the edge of the last map.
        return mix(current,0.0,blend);
      }
      return current;
    }
    previousSplit=split;
  }
  return 0.0;
}

int pointShadowFaceForAxis(vec3 direction, int axis) {
  float component = direction[axis];
  if (axis == 0) return component >= 0.0 ? 0 : 1;
  if (axis == 1) return component >= 0.0 ? 2 : 3;
  return component >= 0.0 ? 4 : 5;
}

float samplePointShadowFaceDepth(vec3 direction, int lightIndex, int face,
                                 float resolution, float guardTexels) {
  vec2 faceUv;
  float majorAxis;
  if (face == 0) {
    majorAxis = max(direction.x, 1.0e-7);
    faceUv = vec2(-direction.z / majorAxis, -direction.y / majorAxis) * 0.5 + 0.5;
  } else if (face == 1) {
    majorAxis = max(-direction.x, 1.0e-7);
    faceUv = vec2(direction.z / majorAxis, -direction.y / majorAxis) * 0.5 + 0.5;
  } else if (face == 2) {
    majorAxis = max(direction.y, 1.0e-7);
    faceUv = vec2(direction.x / majorAxis, direction.z / majorAxis) * 0.5 + 0.5;
  } else if (face == 3) {
    majorAxis = max(-direction.y, 1.0e-7);
    faceUv = vec2(direction.x / majorAxis, -direction.z / majorAxis) * 0.5 + 0.5;
  } else if (face == 4) {
    majorAxis = max(direction.z, 1.0e-7);
    faceUv = vec2(direction.x / majorAxis, -direction.y / majorAxis) * 0.5 + 0.5;
  } else {
    majorAxis = max(-direction.z, 1.0e-7);
    faceUv = vec2(-direction.x / majorAxis, -direction.y / majorAxis) * 0.5 + 0.5;
  }

  float guardScale = 1.0 + (2.0 * guardTexels) / resolution;
  vec2 guardedUv = vec2(0.5) + (faceUv - vec2(0.5)) / guardScale;
  float layer = float(lightIndex * 6 + face);
  return texture(pointShadowMap, vec3(guardedUv, layer)).r;
}

float samplePointShadowOcclusion(vec3 direction, int lightIndex,
                                   float receiverDepth, float normalizedBias) {
  vec3 magnitude = abs(direction);
  int majorAxis = 0;
  if (magnitude.y > magnitude.x) majorAxis = 1;
  if (magnitude.z > magnitude[majorAxis]) majorAxis = 2;

  int secondAxis;
  if (majorAxis == 0) secondAxis = magnitude.y >= magnitude.z ? 1 : 2;
  else if (majorAxis == 1) secondAxis = magnitude.x >= magnitude.z ? 0 : 2;
  else secondAxis = magnitude.x >= magnitude.y ? 0 : 1;
  int thirdAxis = 3 - majorAxis - secondAxis;

  float resolution = max(drawData.pointLightInfo.y, 1.0);
  float guardTexels = clamp(drawData.pointLightInfo.z, 0.0, 8.0);
  float guardSlope = max((2.0 * guardTexels) / resolution, 1.0e-6);
  float majorMagnitude = magnitude[majorAxis];
  float secondMagnitude = magnitude[secondAxis];
  float thirdMagnitude = magnitude[thirdAxis];

  float primaryDepth = samplePointShadowFaceDepth(
    direction, lightIndex, pointShadowFaceForAxis(direction, majorAxis),
    resolution, guardTexels);
  float visibility = receiverDepth - normalizedBias > primaryDepth ? 1.0 : 0.0;

  // Blend the secondary and tertiary face comparisons smoothly across the
  // overlap. The OR is conservative near the seam, while the smooth weight
  // prevents a hard change when a ray enters or leaves the guard band.
  if (secondMagnitude > 1.0e-7) {
    float edgeDistance = majorMagnitude / secondMagnitude - 1.0;
    if (edgeDistance <= guardSlope + 1.0e-6) {
      float adjacentDepth = samplePointShadowFaceDepth(
        direction, lightIndex, pointShadowFaceForAxis(direction, secondAxis),
        resolution, guardTexels);
      float adjacentOcclusion =
        receiverDepth - normalizedBias > adjacentDepth ? 1.0 : 0.0;
      float overlapWeight = 1.0 - smoothstep(0.0, guardSlope, edgeDistance);
      visibility = mix(visibility, max(visibility, adjacentOcclusion), overlapWeight);
    }
  }
  if (thirdMagnitude > 1.0e-7) {
    float edgeDistance = majorMagnitude / thirdMagnitude - 1.0;
    if (edgeDistance <= guardSlope + 1.0e-6) {
      float adjacentDepth = samplePointShadowFaceDepth(
        direction, lightIndex, pointShadowFaceForAxis(direction, thirdAxis),
        resolution, guardTexels);
      float adjacentOcclusion =
        receiverDepth - normalizedBias > adjacentDepth ? 1.0 : 0.0;
      float overlapWeight = 1.0 - smoothstep(0.0, guardSlope, edgeDistance);
      visibility = mix(visibility, max(visibility, adjacentOcclusion), overlapWeight);
    }
  }
  return clamp(visibility, 0.0, 1.0);
}

float calculatePointShadowOcclusion(int lightIndex, vec3 n, vec3 lightDirection,
                                      float receiverDistance) {
  if (drawData.cameraForward.w < 0.5) return 0.0;
  vec4 positionRange = drawData.pointLightPositionRange[lightIndex];
  vec4 shadowSettings = drawData.pointLightShadowSettings[lightIndex];
  float farPlane = max(positionRange.w, 0.05);
  if (shadowSettings.x < 0.5 || receiverDistance <= 0.0 ||
      receiverDistance >= farPlane) return 0.0;

  vec3 lightToReceiver = worldPosition - positionRange.xyz;
  float directionLengthSquared = dot(lightToReceiver, lightToReceiver);
  if (directionLengthSquared < 1.0e-8) return 0.0;
  vec3 direction = lightToReceiver * inversesqrt(directionLengthSquared);

  // Frisvad's frame removes the old abrupt switch near the +/-Y poles.
  // Only the -Z singular point uses a finite fallback frame.
  vec3 tangent;
  vec3 bitangent;
  if (direction.z < -0.9999999) {
    tangent = vec3(0.0, -1.0, 0.0);
    bitangent = vec3(-1.0, 0.0, 0.0);
  } else {
    float a = 1.0 / (1.0 + direction.z);
    float b = -direction.x * direction.y * a;
    tangent = normalize(vec3(1.0 - direction.x * direction.x * a,
                             b, -direction.x));
    bitangent = normalize(vec3(b,
                               1.0 - direction.y * direction.y * a,
                               -direction.y));
  }

  float resolution = max(drawData.pointLightInfo.y, 1.0);
  float radiusTexels = clamp(shadowSettings.z, 0.0, 8.0);
  float angularRadius = atan((2.0 * radiusTexels) / resolution);
  float ndotl = max(dot(n, lightDirection), 0.0);
  float worldBias = clamp(shadowSettings.y, 0.0, 0.5) *
                    (1.0 + 2.0 * (1.0 - ndotl));
  float receiverDepth = receiverDistance / farPlane;
  float normalizedBias = worldBias / farPlane;
  int sampleCount = clamp(int(shadowSettings.w + 0.5), 4, 32);
  float occlusion = 0.0;
  float totalWeight = 0.0;

  for (int sampleIndex = 0; sampleIndex < 32; ++sampleIndex) {
    if (sampleIndex >= sampleCount) break;
    vec2 poisson = SHADOW_POISSON[sampleIndex];
    vec3 offset = tangent * poisson.x + bitangent * poisson.y;
    vec3 sampleDirection = normalize(direction + offset * tan(angularRadius));
    float tapOcclusion = samplePointShadowOcclusion(
      sampleDirection, lightIndex, receiverDepth, normalizedBias);
    float weight = 1.0 - smoothstep(0.75, 1.0, length(poisson)) * 0.25;
    occlusion += tapOcclusion * weight;
    totalWeight += weight;
  }
  return clamp(occlusion / max(totalWeight, 0.0001), 0.0, 1.0);
}

vec3 cascadeDebugColor(int cascade){
  if(cascade==0)return vec3(0.95,0.24,0.20);
  if(cascade==1)return vec3(0.20,0.85,0.35);
  if(cascade==2)return vec3(0.20,0.48,0.98);
  return vec3(0.88,0.48,0.95);
}
vec3 shadePbr(vec3 base,vec3 n,vec3 v,vec3 l,vec3 radiance,float metallic,float roughness,float visibility,float clearcoat,float coatRoughness){
  vec3 h=normalize(v+l);float nl=max(dot(n,l),0.0);float nv=max(dot(n,v),0.0001);
  vec3 f0=mix(vec3(0.04),base,metallic);vec3 f=fresnelSchlick(max(dot(h,v),0.0),f0);
  float d=distributionGGX(n,h,roughness);float g=geometrySchlickGGX(nv,roughness)*geometrySchlickGGX(nl,roughness);
  vec3 spec=(d*g*f)/max(4.0*nv*max(nl,0.0001),0.001);
  vec3 kd=(vec3(1.0)-f)*(1.0-metallic);
  float cf=0.04+0.96*pow(clamp(1.0-max(dot(h,v),0.0),0.0,1.0),5.0);
  float cd=distributionGGX(n,h,coatRoughness);
  float cg=geometrySchlickGGX(nv,coatRoughness)*geometrySchlickGGX(nl,coatRoughness);
  float cs=(cd*cg*cf)/max(4.0*nv*max(nl,0.0001),0.001);
  vec3 baseLayer=(kd*base/PI+spec)*(1.0-clearcoat*cf);
  return (baseLayer+vec3(clearcoat*cs))*radiance*nl*visibility;
}
vec3 shadeToon(vec3 base,vec3 n,vec3 l,vec3 lc){float ndl=max(dot(n,l),0.0);float band=ndl<0.28?0.34:(ndl<0.66?0.68:1.0);return base*lc*band+base*0.08;}
vec3 multiBounceDiffuseVisibility(vec3 albedo,float ao){
  vec3 a=2.0404*albedo-0.3324;
  vec3 b=-4.7951*albedo+0.6417;
  vec3 c=2.7552*albedo+0.6903;
  return max(vec3(ao),((ao*a+b)*ao+c)*ao);
}
float specularOcclusion(float nDotV,float ao,float roughness){
  float exponent=exp2(-16.0*roughness-1.0);
  return clamp(pow(max(nDotV+ao,0.0),exponent)-1.0+ao,0.0,1.0);
}
vec3 shadeImageBasedLighting(vec3 base,vec3 n,vec3 v,float metallic,float roughness,float ao,
                             float clearcoat,float clearcoatRoughness){
  float nDotV=max(dot(n,v),0.001);
  vec3 f0=mix(vec3(0.04),base,metallic);
  vec3 fresnel=fresnelSchlickRoughness(nDotV,f0,roughness);
  vec3 diffuseWeight=(vec3(1.0)-fresnel)*(1.0-metallic);
  vec3 diffuseIrradiance=texture(irradianceMap,n).rgb;
  vec3 reflectionDirection=reflect(-v,n);
  float maxReflectionMip=float(max(textureQueryLevels(prefilteredEnvironmentMap)-1,0));
  vec3 prefiltered=textureLod(prefilteredEnvironmentMap,reflectionDirection,
                              roughness*maxReflectionMip).rgb;
  vec2 brdf=texture(brdfIntegrationLut,vec2(nDotV,roughness)).rg;
  vec3 specular=prefiltered*(fresnel*brdf.x+brdf.y);
  if(clearcoat>0.001){
    float coatF=0.04+0.96*pow(clamp(1.0-nDotV,0.0,1.0),5.0);
    vec3 coatPrefiltered=textureLod(prefilteredEnvironmentMap,reflectionDirection,
                                    clearcoatRoughness*maxReflectionMip).rgb;
    vec2 coatBrdf=texture(brdfIntegrationLut,vec2(nDotV,clearcoatRoughness)).rg;
    vec3 coatSpecular=coatPrefiltered*(vec3(coatF)*coatBrdf.x+vec3(coatBrdf.y));
    specular=mix(specular,coatSpecular,clearcoat);
  }
  // Diffuse multi-bounce visibility approximates light lost and re-emitted by
  // coloured cavities instead of crushing all indirect light with scalar AO.
  vec3 diffuse=diffuseWeight*base*diffuseIrradiance/PI;
  diffuse*=multiBounceDiffuseVisibility(base,ao);

  // Preserve broad specular environment energy in open views while suppressing
  // reflections inside deeply occluded, rough creases.
  vec3 sharpEnvironment=texture(environmentMap,reflectionDirection).rgb;
  specular=mix(specular,sharpEnvironment*fresnel,1.0-smoothstep(0.0,0.08,roughness));
  specular*=specularOcclusion(nDotV,ao,roughness);
  return diffuse+specular;
}
void main(){
  vec4 baseSample=texture(baseColorMap,texCoord);
  vec3 base=max(drawData.baseColor.rgb*vertexColor*baseSample.rgb,vec3(0.0));
  vec3 geometricNormal=normalize(worldNormal);
  vec3 n=geometricNormal;vec3 t=worldTangent.xyz-n*dot(n,worldTangent.xyz);
  if(dot(t,t)<1.0e-8)t=cross(abs(n.y)<0.99?vec3(0,1,0):vec3(1,0,0),n);
  t=normalize(t);vec3 b=normalize(cross(n,t))*worldTangent.w;
  vec3 tangentNormal=texture(normalMap,texCoord).xyz*2.0-1.0;
  n=normalize(mat3(t,b,n)*tangentNormal);
  vec4 mr=texture(metallicRoughnessMap,texCoord);
  float metallic=clamp(drawData.materialParams.x*mr.b,0.0,1.0);
  float roughness=clamp(drawData.materialParams.y*mr.g,0.04,1.0);
  float ao=clamp(drawData.materialParams.z*texture(occlusionMap,texCoord).r,0.0,1.0);
  int model=int(drawData.materialParams.w+0.5);
  float clearcoat=clamp(drawData.surfaceParams.x,0.0,1.0);
  float coatRoughness=clamp(drawData.surfaceParams.y,0.04,1.0);
  float wetness=clamp(drawData.surfaceParams.z,0.0,1.0);
  float dust=clamp(drawData.surfaceParams.w,0.0,1.0);
  float effectiveRoughness=clamp(mix(roughness,min(roughness,0.12),wetness)+dust*0.22,0.04,1.0);
  vec3 weatheredBase=mix(base,vec3(0.22,0.19,0.14),dust*0.28);
  vec3 l=normalize(-drawData.lightDirectionIntensity.xyz);
  vec3 light=drawData.lightColor.rgb*max(drawData.lightDirectionIntensity.w,0.0);
  vec3 v=normalize(drawData.cameraPosition.xyz-worldPosition);
  // Shadow receiver bias follows the geometric normal, not the perturbed
  // normal-map shading vector, to avoid tiny normal-map details detaching shadows.
  float visibility=1.0-calculateDirectionalShadow(geometricNormal,l);
  vec3 color;
  if(model==1)color=shadeToon(base,n,l,light)*mix(0.30,1.0,visibility);
  else if(model==2)color=base;
  else {
    color=shadePbr(weatheredBase,n,v,l,light,metallic,effectiveRoughness,visibility,clearcoat,coatRoughness);
    color+=shadeImageBasedLighting(weatheredBase,n,v,metallic,effectiveRoughness,ao,clearcoat,coatRoughness);
  }

  // Local point lights share the same PBR BRDF but use physical distance falloff
  // and their own six-face radial-depth cubemap visibility.
  if (model != 2) {
    int pointLightCount = clamp(int(drawData.pointLightInfo.x + 0.5), 0, 4);
    for (int lightIndex = 0; lightIndex < 4; ++lightIndex) {
      if (lightIndex >= pointLightCount) break;
      vec4 positionRange = drawData.pointLightPositionRange[lightIndex];
      vec4 colorIntensity = drawData.pointLightColorIntensity[lightIndex];
      vec3 toLight = positionRange.xyz - worldPosition;
      float distanceToLight = length(toLight);
      float range = max(positionRange.w, 0.05);
      if (distanceToLight <= 0.001 || distanceToLight >= range) continue;

      vec3 pointL = toLight / distanceToLight;
      float rangeFade = 1.0 - smoothstep(range * 0.82, range, distanceToLight);
      float attenuation = rangeFade * rangeFade /
                          max(distanceToLight * distanceToLight, 0.25);
      vec3 pointRadiance = colorIntensity.rgb *
                           max(colorIntensity.a, 0.0) * attenuation;
      float pointVisibility = 1.0 - calculatePointShadowOcclusion(
        lightIndex, geometricNormal, pointL, distanceToLight);

      if (model == 1) {
        float ndl = max(dot(n, pointL), 0.0);
        float band = ndl < 0.28 ? 0.34 : (ndl < 0.66 ? 0.68 : 1.0);
        color += base * pointRadiance * band * pointVisibility;
      } else {
        color += shadePbr(weatheredBase, n, v, pointL, pointRadiance,
                          metallic, effectiveRoughness, pointVisibility,
                          clearcoat, coatRoughness);
      }
    }
  }

  if (model != 2) {
    int spotLightCount = clamp(int(drawData.spotLightInfo.x + 0.5), 0, 4);
    for (int lightIndex = 0; lightIndex < 4; ++lightIndex) {
      if (lightIndex >= spotLightCount) break;
      vec4 positionRange = drawData.spotLightPositionRange[lightIndex];
      vec4 directionInner = drawData.spotLightDirectionInnerCos[lightIndex];
      vec4 colorIntensity = drawData.spotLightColorIntensity[lightIndex];
      float outerCos = clamp(drawData.spotLightConeSettings[lightIndex].x, -1.0, 1.0);
      vec3 toLight = positionRange.xyz - worldPosition;
      float distanceToLight = length(toLight);
      float range = max(positionRange.w, 0.05);
      if (distanceToLight <= 0.001 || distanceToLight >= range) continue;

      vec3 spotL = toLight / distanceToLight;
      float coneCos = dot(normalize(directionInner.xyz), -spotL);
      float coneFactor = smoothstep(outerCos, clamp(directionInner.w, outerCos, 1.0), coneCos);
      if (coneFactor <= 0.0001) continue;

      float rangeFade = 1.0 - smoothstep(range * 0.82, range, distanceToLight);
      float attenuation = coneFactor * rangeFade * rangeFade /
                          max(distanceToLight * distanceToLight, 0.25);
      vec3 spotRadiance = colorIntensity.rgb *
                          max(colorIntensity.a, 0.0) * attenuation;

      if (model == 1) {
        float ndl = max(dot(n, spotL), 0.0);
        float band = ndl < 0.28 ? 0.34 : (ndl < 0.66 ? 0.68 : 1.0);
        color += base * spotRadiance * band;
      } else {
        color += shadePbr(weatheredBase, n, v, spotL, spotRadiance,
                          metallic, effectiveRoughness, 1.0,
                          clearcoat, coatRoughness);
      }
    }
  }

  color+=drawData.emissiveData.rgb*max(drawData.emissiveData.w,0.0)*texture(emissiveMap,texCoord).rgb;
  if(drawData.shadowSettings.w>0.5&&drawData.cameraForward.w>0.5&&drawData.lightColor.a>0.5){
    int cascade=shadowCascadeForDepth(cameraShadowDepth());
    if(cascade>=0)color=mix(color,cascadeDebugColor(cascade),0.38);
  }
  outColor=vec4(color,drawData.baseColor.a*baseSample.a);
  // G-buffer guides for screen-space ray effects. Non-PBR objects opt out of
  // reflective tracing by writing maximum roughness and zero metallic.
  outNormalRoughness=vec4(n,model==0?effectiveRoughness:1.0);
  outAlbedoMetallic=vec4(weatheredBase,model==0?metallic:0.0);
}
