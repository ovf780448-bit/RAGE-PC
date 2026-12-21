#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outDepthRange;
layout(set = 0, binding = 0) uniform sampler2D sourceDepthOrRange;
layout(push_constant) uniform DepthPyramidSettings {
  int sourceIsRange;
} settings;

void main() {
  ivec2 sourceSize = textureSize(sourceDepthOrRange, 0);
  ivec2 destinationPixel = ivec2(gl_FragCoord.xy);
  ivec2 base = destinationPixel * 2;
  ivec2 destinationSize = max(sourceSize / 2, ivec2(1));
  bool includeEdgeColumn = destinationPixel.x == destinationSize.x - 1 &&
                           (sourceSize.x & 1) != 0;
  bool includeEdgeRow = destinationPixel.y == destinationSize.y - 1 &&
                        (sourceSize.y & 1) != 0;
  float minimumDepth = 1.0;
  float maximumDepth = 0.0;

  // Vulkan mip extents use floor division. The final destination texel must
  // also absorb any odd source edge so that the min/max range stays conservative.
  for (int y = 0; y < 3; ++y) {
    if (y == 2 && !includeEdgeRow) continue;
    for (int x = 0; x < 3; ++x) {
      if (x == 2 && !includeEdgeColumn) continue;
      ivec2 pixel = min(base + ivec2(x, y), sourceSize - 1);
      vec4 sampleValue = texelFetch(sourceDepthOrRange, pixel, 0);
      float sampleMinimum = sampleValue.r;
      float sampleMaximum = settings.sourceIsRange != 0 ? sampleValue.g : sampleValue.r;
      minimumDepth = min(minimumDepth, sampleMinimum);
      maximumDepth = max(maximumDepth, sampleMaximum);
    }
  }

  outDepthRange = vec4(minimumDepth, maximumDepth, 0.0, 1.0);
}
