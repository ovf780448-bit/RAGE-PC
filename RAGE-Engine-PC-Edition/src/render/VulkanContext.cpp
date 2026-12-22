#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "render/VulkanContext.hpp"
#include "render/RenderGraph.hpp"
#include "render/ViewFrustum.hpp"
#include "render/EnvironmentMap.hpp"
#include "render/PhysicalAtmosphere.hpp"
#include "render/ScreenSpaceSettings.hpp"
#include "render/CloudSettings.hpp"
#include "render/MaterialTextureMipmaps.hpp"

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>

#include <algorithm>
#include <cmath>
#include <array>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <limits>
#include <vector>
#include <unordered_set>
#include <system_error>
#include <new>

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace rage {
namespace {

constexpr const char* kSwapchainExtension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;

struct Vertex {
  glm::vec3 position;
  glm::vec3 color;
  glm::vec3 normal;
  glm::vec2 texCoord{0.0F};
  glm::vec4 tangent{1.0F, 0.0F, 0.0F, 1.0F};
};
static_assert(sizeof(MeshVertex) == sizeof(Vertex),
              "Scene and Vulkan vertex structures must have identical layouts.");

constexpr std::array<Vertex, 24> kCubeVertices{{
  // Negative Z face
  {{-1.0F, -1.0F, -1.0F}, {0.34F, 0.39F, 0.44F}, {0.0F, 0.0F, -1.0F}},
  {{ 1.0F, -1.0F, -1.0F}, {0.34F, 0.39F, 0.44F}, {0.0F, 0.0F, -1.0F}},
  {{ 1.0F,  1.0F, -1.0F}, {0.34F, 0.39F, 0.44F}, {0.0F, 0.0F, -1.0F}},
  {{-1.0F,  1.0F, -1.0F}, {0.34F, 0.39F, 0.44F}, {0.0F, 0.0F, -1.0F}},
  // Positive Z face
  {{-1.0F, -1.0F,  1.0F}, {0.43F, 0.49F, 0.55F}, {0.0F, 0.0F,  1.0F}},
  {{ 1.0F, -1.0F,  1.0F}, {0.43F, 0.49F, 0.55F}, {0.0F, 0.0F,  1.0F}},
  {{ 1.0F,  1.0F,  1.0F}, {0.43F, 0.49F, 0.55F}, {0.0F, 0.0F,  1.0F}},
  {{-1.0F,  1.0F,  1.0F}, {0.43F, 0.49F, 0.55F}, {0.0F, 0.0F,  1.0F}},
  // Negative Y face
  {{-1.0F, -1.0F, -1.0F}, {0.25F, 0.29F, 0.34F}, {0.0F, -1.0F, 0.0F}},
  {{ 1.0F, -1.0F, -1.0F}, {0.25F, 0.29F, 0.34F}, {0.0F, -1.0F, 0.0F}},
  {{ 1.0F, -1.0F,  1.0F}, {0.25F, 0.29F, 0.34F}, {0.0F, -1.0F, 0.0F}},
  {{-1.0F, -1.0F,  1.0F}, {0.25F, 0.29F, 0.34F}, {0.0F, -1.0F, 0.0F}},
  // Positive Y face
  {{-1.0F,  1.0F, -1.0F}, {0.62F, 0.67F, 0.70F}, {0.0F,  1.0F, 0.0F}},
  {{ 1.0F,  1.0F, -1.0F}, {0.62F, 0.67F, 0.70F}, {0.0F,  1.0F, 0.0F}},
  {{ 1.0F,  1.0F,  1.0F}, {0.62F, 0.67F, 0.70F}, {0.0F,  1.0F, 0.0F}},
  {{-1.0F,  1.0F,  1.0F}, {0.62F, 0.67F, 0.70F}, {0.0F,  1.0F, 0.0F}},
  // Negative X face
  {{-1.0F, -1.0F, -1.0F}, {0.29F, 0.34F, 0.39F}, {-1.0F, 0.0F, 0.0F}},
  {{-1.0F, -1.0F,  1.0F}, {0.29F, 0.34F, 0.39F}, {-1.0F, 0.0F, 0.0F}},
  {{-1.0F,  1.0F,  1.0F}, {0.29F, 0.34F, 0.39F}, {-1.0F, 0.0F, 0.0F}},
  {{-1.0F,  1.0F, -1.0F}, {0.29F, 0.34F, 0.39F}, {-1.0F, 0.0F, 0.0F}},
  // Positive X face
  {{ 1.0F, -1.0F, -1.0F}, {0.51F, 0.56F, 0.60F}, {1.0F, 0.0F, 0.0F}},
  {{ 1.0F,  1.0F, -1.0F}, {0.51F, 0.56F, 0.60F}, {1.0F, 0.0F, 0.0F}},
  {{ 1.0F,  1.0F,  1.0F}, {0.51F, 0.56F, 0.60F}, {1.0F, 0.0F, 0.0F}},
  {{ 1.0F, -1.0F,  1.0F}, {0.51F, 0.56F, 0.60F}, {1.0F, 0.0F, 0.0F}}
}};

constexpr std::array<std::uint16_t, 36> kCubeIndices{{
  0, 2, 1, 0, 3, 2,
  4, 5, 6, 4, 6, 7,
  8, 9, 10, 8, 10, 11,
  12, 15, 14, 12, 14, 13,
  16, 17, 18, 16, 18, 19,
  20, 21, 22, 20, 22, 23
}};

struct TransformPushConstants {
  glm::mat4 modelViewProjection;
};

struct alignas(16) SkyPushConstants {
  glm::mat4 inverseViewProjection{1.0F};
  glm::vec4 cloudSettings{1.0F, 0.56F, 0.82F, 34.0F};
  glm::vec4 cloudMotion{42.0F, 1.3F, 0.68F, 1.0F};
  glm::vec4 cloudLighting{40.0F, 4.0F, 0.42F, 0.0F};
  glm::vec4 cloudExtra{1.0F, 0.0F, 0.0F, 0.0F};
};
static_assert(sizeof(SkyPushConstants) == 128,
              "Sky push constants must fit the Vulkan 128-byte minimum and match the cloud shader.");
static_assert(sizeof(TransformPushConstants) == 64,
              "Transform push constants must fit Vulkan's guaranteed 128-byte limit.");

struct alignas(16) ToneMapPushConstants {
  std::int32_t swapchainIsSrgb{1};
  float exposureMultiplier{1.0F};
  float ssgiStrength{0.45F};
  float ssrStrength{1.0F};
  glm::vec4 viewportUvTransform{0.0F, 0.0F, 1.0F, 1.0F};
};
static_assert(sizeof(ToneMapPushConstants) == 32,
              "Tone-mapping push constants must match the fragment shader.");
static_assert(offsetof(ToneMapPushConstants, viewportUvTransform) == 16,
              "Tone-map viewport UV transform must keep std430 vec4 alignment.");

struct alignas(16) ScreenSpaceUniformData {
  glm::mat4 inverseViewProjection{1.0F};
  glm::mat4 viewProjection{1.0F};
  glm::vec4 cameraPosition{0.0F};
  glm::vec4 viewportUvTransform{0.0F, 0.0F, 1.0F, 1.0F};
  glm::vec4 screenInfo{1.0F, 1.0F, 1.0F, 1.0F};
  // SSR max distance, depth thickness, SSGI radius in pixels, SSGI enabled flag.
  glm::vec4 traceParameters{80.0F, 0.14F, 48.0F, 1.0F};
  glm::mat4 previousViewProjection{1.0F};
  // history valid, history weight, depth rejection threshold, normal dot threshold
  glm::vec4 temporalSettings{0.0F, 0.88F, 0.003F, 0.82F};
  glm::vec4 previousViewportUvTransform{0.0F, 0.0F, 1.0F, 1.0F};
  glm::vec4 frameInfo{0.0F};
};
static_assert(sizeof(ScreenSpaceUniformData) == 304,
              "Screen-space uniform block must match SSR/SSGI std140 layout.");
static_assert(offsetof(ScreenSpaceUniformData, viewportUvTransform) == 144 &&
              offsetof(ScreenSpaceUniformData, screenInfo) == 160 &&
              offsetof(ScreenSpaceUniformData, traceParameters) == 176 &&
              offsetof(ScreenSpaceUniformData, previousViewProjection) == 192 &&
              offsetof(ScreenSpaceUniformData, temporalSettings) == 256 &&
              offsetof(ScreenSpaceUniformData, previousViewportUvTransform) == 272 &&
              offsetof(ScreenSpaceUniformData, frameInfo) == 288,
              "Screen-space temporal history fields must match shader std140 offsets.");

struct alignas(16) LocalLightUniformData {
  glm::vec4 positionRange{0.0F};
  glm::vec4 colorIntensity{0.0F};
  glm::vec4 directionOuterCos{0.0F};
  glm::vec4 typeInnerCos{0.0F};
};

struct alignas(16) DrawUniformData {
  glm::mat4 model{1.0F};
  glm::vec4 baseColor{1.0F};
  glm::vec4 materialParams{0.0F, 0.75F, 1.0F, 0.0F};
  glm::vec4 emissiveData{0.0F};
  glm::vec4 lightDirectionIntensity{-0.4F, -1.0F, -0.3F, 1.0F};
  glm::vec4 lightColor{1.0F};
  glm::vec4 cameraPosition{0.0F, 0.0F, 0.0F, 1.0F};
  glm::vec4 cameraForward{0.0F, 0.0F, -1.0F, 0.0F};
  std::array<glm::mat4, 4> lightViewProjection{
    glm::mat4(1.0F), glm::mat4(1.0F), glm::mat4(1.0F), glm::mat4(1.0F)};
  glm::vec4 shadowCascadeSplits{35.0F, 100.0F, 180.0F, 300.0F};
  glm::vec4 shadowCascadeTexelWorldSize{0.0F};
  glm::vec4 shadowSettings{0.10F, 0.0007F, 0.35F, 0.0F};
  glm::vec4 surfaceParams{0.0F, 0.1F, 0.0F, 0.0F}; // clearcoat, coat roughness, wetness, dust
  glm::vec4 shadowFilterSettings{1.0F, 2.0F, 4.0F, 16.0F}; // filter, PCF radius, PCSS light size, blocker samples
  glm::vec4 shadowQualitySettings{16.0F, 0.0F, 0.0F, 0.0F}; // PCSS filter samples
  glm::vec4 environmentSettings{1.0F, 0.0F, 0.0F, 0.0F}; // IBL intensity, Y rotation radians
  glm::vec4 localLightSettings{0.0F}; // active local light count
  std::array<LocalLightUniformData, kMaxLocalLights> localLights{};
  std::array<glm::mat4, 4> localSpotShadowViewProjection{
    glm::mat4(1.0F), glm::mat4(1.0F), glm::mat4(1.0F), glm::mat4(1.0F)};
  std::array<glm::mat4, 12> localPointShadowViewProjection{};
};
static_assert(sizeof(DrawUniformData) == 2608,
              "Draw uniform block must match std140 shader layout.");
static_assert(offsetof(DrawUniformData, shadowCascadeSplits) == 432 &&
              offsetof(DrawUniformData, shadowCascadeTexelWorldSize) == 448 &&
              offsetof(DrawUniformData, shadowSettings) == 464 &&
              offsetof(DrawUniformData, surfaceParams) == 480 &&
              offsetof(DrawUniformData, shadowFilterSettings) == 496 &&
              offsetof(DrawUniformData, shadowQualitySettings) == 512 &&
              offsetof(DrawUniformData, environmentSettings) == 528 &&
              offsetof(DrawUniformData, localLightSettings) == 544 &&
              offsetof(DrawUniformData, localLights) == 560 &&
              offsetof(DrawUniformData, localSpotShadowViewProjection) == 1584 &&
              offsetof(DrawUniformData, localPointShadowViewProjection) == 1840,
              "Shadow and environment uniform fields must match the GLSL std140 layout.");

struct SwapchainSupport {
  VkSurfaceCapabilitiesKHR capabilities{};
  std::vector<VkSurfaceFormatKHR> formats;
  std::vector<VkPresentModeKHR> presentModes;
};

bool checkVk(VkResult result, const char* operation) {
  if (result == VK_SUCCESS) return true;
  std::cerr << operation << " failed with VkResult " << result << '\n';
  return false;
}

std::filesystem::path executableDirectory() {
  std::wstring path(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (length == 0 || length >= static_cast<DWORD>(path.size())) {
    std::cerr << "Could not determine the executable directory; using the working directory.\n";
    return std::filesystem::current_path();
  }
  path.resize(length);
  return std::filesystem::path(path).parent_path();
}

bool supportsSwapchain(VkPhysicalDevice device) {
  std::uint32_t count = 0;
  if (vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr) != VK_SUCCESS) return false;
  std::vector<VkExtensionProperties> extensions(count);
  if (vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data()) != VK_SUCCESS) return false;
  for (const auto& extension : extensions) {
    if (std::string(extension.extensionName) == kSwapchainExtension) return true;
  }
  return false;
}

SwapchainSupport querySwapchainSupport(VkPhysicalDevice device, VkSurfaceKHR surface) {
  SwapchainSupport support;
  if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, surface, &support.capabilities) != VK_SUCCESS) return support;

  std::uint32_t count = 0;
  if (vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &count, nullptr) != VK_SUCCESS) return support;
  support.formats.resize(count);
  if (count > 0 && vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &count, support.formats.data()) != VK_SUCCESS) {
    support.formats.clear();
    return support;
  }

  count = 0;
  if (vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, &count, nullptr) != VK_SUCCESS) return support;
  support.presentModes.resize(count);
  if (count > 0 && vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, &count, support.presentModes.data()) != VK_SUCCESS) {
    support.presentModes.clear();
  }
  return support;
}

VkSurfaceFormatKHR chooseSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& formats) {
  if (formats.size() == 1 && formats.front().format == VK_FORMAT_UNDEFINED) {
    return {VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
  }
  for (const auto& format : formats) {
    if (format.format == VK_FORMAT_B8G8R8A8_SRGB &&
        format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) return format;
  }
  return formats.front();
}

VkCompositeAlphaFlagBitsKHR chooseCompositeAlpha(VkCompositeAlphaFlagsKHR supported) {
  constexpr std::array candidates{
    VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
    VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
    VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
    VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
  };
  for (const auto candidate : candidates) {
    if ((supported & candidate) != 0) return candidate;
  }
  return VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
}

VkPresentModeKHR choosePresentMode(const std::vector<VkPresentModeKHR>& modes) {
  for (const auto mode : modes) {
    if (mode == VK_PRESENT_MODE_MAILBOX_KHR) return mode;
  }
  return VK_PRESENT_MODE_FIFO_KHR;
}

VkExtent2D chooseExtent(const VkSurfaceCapabilitiesKHR& capabilities, GLFWwindow* window) {
  if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
    return capabilities.currentExtent;
  }
  int width = 0;
  int height = 0;
  glfwGetFramebufferSize(window, &width, &height);
  VkExtent2D extent{static_cast<std::uint32_t>(std::max(width, 0)),
                    static_cast<std::uint32_t>(std::max(height, 0))};
  extent.width = std::clamp(extent.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
  extent.height = std::clamp(extent.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
  return extent;
}

VkShaderModule createShaderModule(VkDevice device, const std::vector<std::uint32_t>& code) {
  VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  info.codeSize = code.size() * sizeof(std::uint32_t);
  info.pCode = code.data();
  VkShaderModule module = VK_NULL_HANDLE;
  if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) return VK_NULL_HANDLE;
  return module;
}

std::uint16_t floatToHalf(float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  const std::uint32_t sign = (bits >> 16U) & 0x8000U;
  const std::uint32_t exponent = (bits >> 23U) & 0xffU;
  std::uint32_t mantissa = bits & 0x7fffffU;
  if (exponent == 0xffU) {
    return static_cast<std::uint16_t>(sign | (mantissa == 0U ? 0x7c00U : 0x7e00U));
  }
  int halfExponent = static_cast<int>(exponent) - 127 + 15;
  if (halfExponent >= 31) return static_cast<std::uint16_t>(sign | 0x7c00U);
  if (halfExponent <= 0) {
    if (halfExponent < -10) return static_cast<std::uint16_t>(sign);
    mantissa |= 0x800000U;
    const unsigned int shift = static_cast<unsigned int>(14 - halfExponent);
    const std::uint32_t rounded = (mantissa + (1U << (shift - 1U))) >> shift;
    return static_cast<std::uint16_t>(sign | rounded);
  }
  mantissa += 0x1000U;
  if ((mantissa & 0x800000U) != 0U) {
    mantissa = 0U;
    ++halfExponent;
    if (halfExponent >= 31) return static_cast<std::uint16_t>(sign | 0x7c00U);
  }
  return static_cast<std::uint16_t>(sign |
    (static_cast<std::uint32_t>(halfExponent) << 10U) | (mantissa >> 13U));
}

bool decodeWicImageRgba(const std::filesystem::path& path,
                         std::uint32_t& width, std::uint32_t& height,
                         std::vector<std::uint8_t>& pixels) {
  const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool uninitializeCom = SUCCEEDED(comResult);
  if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE) return false;
  struct ComUninitializer {
    bool active;
    ~ComUninitializer() { if (active) CoUninitialize(); }
  } comUninitializer{uninitializeCom};

  Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
  HRESULT result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(factory.GetAddressOf()));
  if (FAILED(result)) return false;
  Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
  result = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                               WICDecodeMetadataCacheOnLoad,
                                               decoder.GetAddressOf());
  if (FAILED(result)) return false;
  Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
  result = decoder->GetFrame(0, frame.GetAddressOf());
  if (FAILED(result)) return false;

  UINT imageWidth = 0, imageHeight = 0;
  result = frame->GetSize(&imageWidth, &imageHeight);
  if (FAILED(result) || imageWidth == 0 || imageHeight == 0 ||
      imageWidth > 8192U || imageHeight > 8192U ||
      static_cast<std::uint64_t>(imageWidth) * imageHeight > 32ULL * 1024ULL * 1024ULL) {
    std::cerr << "Texture dimensions exceed the 8192px / 32M-pixel import limit: "
              << path.string() << "\n";
    return false;
  }

  Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
  result = factory->CreateFormatConverter(converter.GetAddressOf());
  if (FAILED(result)) return false;
  result = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                  WICBitmapDitherTypeNone, nullptr, 0.0,
                                  WICBitmapPaletteTypeCustom);
  if (FAILED(result)) return false;

  const std::uint64_t stride64 = static_cast<std::uint64_t>(imageWidth) * 4ULL;
  const std::uint64_t byteCount64 = stride64 * imageHeight;
  if (stride64 > std::numeric_limits<UINT>::max() ||
      byteCount64 > std::numeric_limits<UINT>::max() ||
      byteCount64 > std::numeric_limits<std::size_t>::max()) return false;
  try {
    pixels.resize(static_cast<std::size_t>(byteCount64));
  } catch (const std::bad_alloc&) { return false; }

  result = converter->CopyPixels(nullptr, static_cast<UINT>(stride64),
                                 static_cast<UINT>(byteCount64), pixels.data());
  if (FAILED(result)) {
    pixels.clear();
    return false;
  }
  width = imageWidth;
  height = imageHeight;
  return true;
}

} // namespace

VulkanContext::~VulkanContext() {
  shutdown();
}

bool VulkanContext::initialize(GLFWwindow* window) {
  if (!window || !createInstance()) return false;
  if (!checkVk(glfwCreateWindowSurface(instance_, window, nullptr, &surface_), "glfwCreateWindowSurface")) return false;
  if (!selectPhysicalDevice() || !createLogicalDevice() || !createDrawDescriptorResources()) return false;
  if (!createSwapchain(window) || !createImageViews() || !createDepthResources() ||
      !createHdrResources() || !createRenderPass() || !createFramebuffers() ||
      !createSceneFramebuffers() || !createGraphicsPipeline() || !createSkyPipeline() ||
      !createShadowResources() || !createShadowRenderPass() ||
      !createShadowFramebuffer() || !createShadowPipeline() ||
      !createCommandPool() || !createDefaultMaterialTextures() ||
      !createDefaultIblResources() || !createScreenSpaceResources() ||
      !createToneMappingResources() || !createToneMappingPipeline() ||
      !createGeometryBuffers() || !createCommandBuffers() ||
      !createImGuiDescriptorPool() || !createSyncObjects() || !initializeEditorUi(window)) {
    return false;
  }
  initialized_ = true;
  return true;
}

bool VulkanContext::createInstance() {
  std::uint32_t extensionCount = 0;
  const char** extensions = glfwGetRequiredInstanceExtensions(&extensionCount);
  if (!extensions || extensionCount == 0) {
    std::cerr << "GLFW did not provide the required Vulkan instance extensions.\n";
    return false;
  }

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "RAGE Engine";
  app.applicationVersion = VK_MAKE_API_VERSION(0, 0, 3, 0);
  app.pEngineName = "RAGE";
  app.engineVersion = VK_MAKE_API_VERSION(0, 0, 3, 0);
  app.apiVersion = VK_API_VERSION_1_2;

  VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  info.pApplicationInfo = &app;
  info.enabledExtensionCount = extensionCount;
  info.ppEnabledExtensionNames = extensions;
  return checkVk(vkCreateInstance(&info, nullptr, &instance_), "vkCreateInstance");
}

bool VulkanContext::selectPhysicalDevice() {
  std::uint32_t count = 0;
  if (!checkVk(vkEnumeratePhysicalDevices(instance_, &count, nullptr), "vkEnumeratePhysicalDevices")) return false;
  if (count == 0) {
    std::cerr << "No Vulkan-capable GPU was found.\n";
    return false;
  }

  std::vector<VkPhysicalDevice> devices(count);
  if (!checkVk(vkEnumeratePhysicalDevices(instance_, &count, devices.data()), "vkEnumeratePhysicalDevices")) return false;

  for (const auto candidate : devices) {
    if (!supportsSwapchain(candidate)) continue;
    const auto support = querySwapchainSupport(candidate, surface_);
    if (support.formats.empty() || support.presentModes.empty()) continue;

    std::uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());

    bool hasGraphics = false;
    bool hasPresent = false;
    std::uint32_t graphicsIndex = 0;
    std::uint32_t presentIndex = 0;
    for (std::uint32_t i = 0; i < familyCount; ++i) {
      if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
        hasGraphics = true;
        graphicsIndex = i;
      }
      VkBool32 canPresent = VK_FALSE;
      if (vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface_, &canPresent) == VK_SUCCESS &&
          canPresent == VK_TRUE) {
        hasPresent = true;
        presentIndex = i;
      }
    }

    if (hasGraphics && hasPresent) {
      physicalDevice_ = candidate;
      graphicsFamily_ = graphicsIndex;
      presentFamily_ = presentIndex;
      VkPhysicalDeviceProperties properties{};
      vkGetPhysicalDeviceProperties(candidate, &properties);
      deviceName_ = properties.deviceName;
      return true;
    }
  }

  std::cerr << "No GPU supports Vulkan graphics and presentation queues.\n";
  return false;
}

bool VulkanContext::createLogicalDevice() {
  const std::array familyIndices{graphicsFamily_, presentFamily_};
  const float priority = 1.0F;
  std::vector<VkDeviceQueueCreateInfo> queues;

  for (const auto family : familyIndices) {
    const bool alreadyAdded = std::any_of(queues.begin(), queues.end(),
      [family](const VkDeviceQueueCreateInfo& queue) { return queue.queueFamilyIndex == family; });
    if (alreadyAdded) continue;

    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = family;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    queues.push_back(queue);
  }

  VkPhysicalDeviceFeatures supportedFeatures{};
  vkGetPhysicalDeviceFeatures(physicalDevice_, &supportedFeatures);
  VkPhysicalDeviceProperties physicalProperties{};
  vkGetPhysicalDeviceProperties(physicalDevice_, &physicalProperties);

  VkPhysicalDeviceFeatures features{};
  samplerAnisotropyEnabled_ = supportedFeatures.samplerAnisotropy == VK_TRUE;
  maxSamplerAnisotropy_ = samplerAnisotropyEnabled_
    ? std::clamp(physicalProperties.limits.maxSamplerAnisotropy, 1.0F, 16.0F)
    : 1.0F;
  features.samplerAnisotropy = samplerAnisotropyEnabled_ ? VK_TRUE : VK_FALSE;

  VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  info.queueCreateInfoCount = static_cast<std::uint32_t>(queues.size());
  info.pQueueCreateInfos = queues.data();
  info.pEnabledFeatures = &features;
  info.enabledExtensionCount = 1;
  info.ppEnabledExtensionNames = &kSwapchainExtension;
  if (!checkVk(vkCreateDevice(physicalDevice_, &info, nullptr, &device_), "vkCreateDevice")) return false;

  std::cout << "Material texture sampling: full mip chains, anisotropy "
            << (samplerAnisotropyEnabled_ ? std::to_string(maxSamplerAnisotropy_) + "x" : std::string("unsupported"))
            << ".\n";

  vkGetDeviceQueue(device_, graphicsFamily_, 0, &graphicsQueue_);
  vkGetDeviceQueue(device_, presentFamily_, 0, &presentQueue_);
  return true;
}

std::uint32_t VulkanContext::findMemoryType(std::uint32_t typeFilter,
                                            VkMemoryPropertyFlags properties) const {
  VkPhysicalDeviceMemoryProperties memoryProperties{};
  vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);
  for (std::uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
    if ((typeFilter & (1U << i)) != 0 &&
        (memoryProperties.memoryTypes[i].propertyFlags & properties) == properties) return i;
  }
  throw std::runtime_error("No compatible Vulkan memory type was found.");
}

bool VulkanContext::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                 VkMemoryPropertyFlags properties, VkBuffer& buffer,
                                 VkDeviceMemory& memory) {
  VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bufferInfo.size = size;
  bufferInfo.usage = usage;
  bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!checkVk(vkCreateBuffer(device_, &bufferInfo, nullptr, &buffer), "vkCreateBuffer")) return false;

  VkMemoryRequirements requirements{};
  vkGetBufferMemoryRequirements(device_, buffer, &requirements);
  VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocation.allocationSize = requirements.size;
  try {
    allocation.memoryTypeIndex = findMemoryType(requirements.memoryTypeBits, properties);
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    vkDestroyBuffer(device_, buffer, nullptr);
    buffer = VK_NULL_HANDLE;
    return false;
  }

  if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &memory), "vkAllocateMemory(buffer)")) {
    vkDestroyBuffer(device_, buffer, nullptr);
    buffer = VK_NULL_HANDLE;
    return false;
  }
  if (!checkVk(vkBindBufferMemory(device_, buffer, memory, 0), "vkBindBufferMemory")) {
    vkFreeMemory(device_, memory, nullptr);
    vkDestroyBuffer(device_, buffer, nullptr);
    memory = VK_NULL_HANDLE;
    buffer = VK_NULL_HANDLE;
    return false;
  }
  return true;
}

bool VulkanContext::copyBuffer(VkBuffer source, VkBuffer destination, VkDeviceSize size) {
  VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
  VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  allocation.commandPool = commandPool_;
  allocation.commandBufferCount = 1;
  if (!checkVk(vkAllocateCommandBuffers(device_, &allocation, &commandBuffer),
               "vkAllocateCommandBuffers(copy)")) return false;

  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  bool success = checkVk(vkBeginCommandBuffer(commandBuffer, &begin), "vkBeginCommandBuffer(copy)");
  if (success) {
    VkBufferCopy region{};
    region.size = size;
    vkCmdCopyBuffer(commandBuffer, source, destination, 1, &region);
    success = checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer(copy)");
  }

  if (success) {
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commandBuffer;
    success = checkVk(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE),
                      "vkQueueSubmit(copy)");
    if (success) success = checkVk(vkQueueWaitIdle(graphicsQueue_), "vkQueueWaitIdle(copy)");
  }

  vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
  return success;
}

bool VulkanContext::createGeometryBuffers() {
  const auto uploadBuffer = [this](const void* sourceData, VkDeviceSize size,
                                   VkBufferUsageFlags finalUsage, const char* label,
                                   VkBuffer& destination, VkDeviceMemory& destinationMemory) {
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      stagingBuffer, stagingMemory)) return false;

    void* mapped = nullptr;
    if (!checkVk(vkMapMemory(device_, stagingMemory, 0, size, 0, &mapped), "vkMapMemory(staging)")) {
      vkDestroyBuffer(device_, stagingBuffer, nullptr);
      vkFreeMemory(device_, stagingMemory, nullptr);
      return false;
    }
    std::memcpy(mapped, sourceData, static_cast<std::size_t>(size));
    vkUnmapMemory(device_, stagingMemory);

    if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT | finalUsage,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, destination, destinationMemory)) {
      vkDestroyBuffer(device_, stagingBuffer, nullptr);
      vkFreeMemory(device_, stagingMemory, nullptr);
      return false;
    }

    const bool copied = copyBuffer(stagingBuffer, destination, size);
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);

    if (!copied) {
      std::cerr << "Failed to upload " << label << " to device-local memory.\n";
      vkDestroyBuffer(device_, destination, nullptr);
      vkFreeMemory(device_, destinationMemory, nullptr);
      destination = VK_NULL_HANDLE;
      destinationMemory = VK_NULL_HANDLE;
      return false;
    }
    return true;
  };

  std::vector<Vertex> vertices(kCubeVertices.begin(), kCubeVertices.end());
  std::vector<std::uint16_t> indices(kCubeIndices.begin(), kCubeIndices.end());
  constexpr std::array<glm::vec2,4> faceUvs{{
    {0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}
  }};
  for (std::size_t face = 0; face < vertices.size() / 4U; ++face) {
    const std::size_t first = face * 4U;
    const glm::vec3 normal = vertices[first].normal;
    const glm::vec3 tangentEdge = vertices[first + 1U].position - vertices[first].position;
    glm::vec3 tangent = tangentEdge - normal * glm::dot(normal, tangentEdge);
    const float tangentLength = glm::length(tangent);
    tangent = tangentLength > 1.0e-6F ? tangent / tangentLength : glm::vec3(1,0,0);
    const glm::vec3 bitangentEdge = vertices[first + 3U].position - vertices[first].position;
    const float handedness = glm::dot(glm::cross(normal, tangent), bitangentEdge) < 0.0F ? -1.0F : 1.0F;
    for (std::size_t corner = 0; corner < 4U; ++corner) {
      vertices[first + corner].texCoord = faceUvs[corner];
      vertices[first + corner].tangent = glm::vec4(tangent, handedness);
    }
  }

  gridFirstIndex_ = static_cast<std::uint32_t>(indices.size());
  gridVertexOffset_ = static_cast<std::uint32_t>(vertices.size());

  const auto appendQuad = [&vertices, &indices, this](
      const glm::vec3& a, const glm::vec3& b,
      const glm::vec3& c, const glm::vec3& d,
      const glm::vec3& color, const glm::vec3& normal) {
    const auto localBase = static_cast<std::uint16_t>(vertices.size() - gridVertexOffset_);
    vertices.push_back({a, color, normal});
    vertices.push_back({b, color, normal});
    vertices.push_back({c, color, normal});
    vertices.push_back({d, color, normal});
    indices.push_back(localBase);
    indices.push_back(static_cast<std::uint16_t>(localBase + 1));
    indices.push_back(static_cast<std::uint16_t>(localBase + 2));
    indices.push_back(localBase);
    indices.push_back(static_cast<std::uint16_t>(localBase + 2));
    indices.push_back(static_cast<std::uint16_t>(localBase + 3));
  };

  constexpr float extent = 40.0F;
  constexpr float gridY = -1.006F;
  constexpr float fineWidth = 0.009F;
  constexpr float majorWidth = 0.016F;
  constexpr glm::vec3 up{0.0F, 1.0F, 0.0F};
  constexpr glm::vec3 fineColor{0.105F, 0.125F, 0.165F};
  constexpr glm::vec3 majorColor{0.19F, 0.21F, 0.27F};

  for (int coordinate = -40; coordinate <= 40; ++coordinate) {
    const bool major = (coordinate % 10) == 0;
    const float halfWidth = major ? majorWidth : fineWidth;
    const glm::vec3 color = major ? majorColor : fineColor;
    const float value = static_cast<float>(coordinate);

    // Lines parallel to world X.
    appendQuad(
      {-extent, gridY, value - halfWidth},
      { extent, gridY, value - halfWidth},
      { extent, gridY, value + halfWidth},
      {-extent, gridY, value + halfWidth},
      color, up);

    // Lines parallel to world Z.
    appendQuad(
      {value - halfWidth, gridY, -extent},
      {value + halfWidth, gridY, -extent},
      {value + halfWidth, gridY,  extent},
      {value - halfWidth, gridY,  extent},
      color, up);
  }

  // World axes use the familiar editor colors: X red, Y green, Z blue.
  constexpr float axisY = -1.001F;
  constexpr float axisWidth = 0.035F;
  constexpr glm::vec3 xColor{0.92F, 0.19F, 0.16F};
  constexpr glm::vec3 yColor{0.22F, 0.88F, 0.34F};
  constexpr glm::vec3 zColor{0.20F, 0.43F, 0.96F};

  appendQuad(
    {-extent, axisY, -axisWidth}, {extent, axisY, -axisWidth},
    {extent, axisY, axisWidth}, {-extent, axisY, axisWidth},
    xColor, up);
  appendQuad(
    {-axisWidth, axisY, -extent}, {axisWidth, axisY, -extent},
    {axisWidth, axisY, extent}, {-axisWidth, axisY, extent},
    zColor, up);

  // The vertical Y axis is built from two thin crossed quads so it stays visible
  // from the common editor camera angles.
  appendQuad(
    {-axisWidth, axisY, -axisWidth}, {axisWidth, axisY, -axisWidth},
    {axisWidth, 5.0F, -axisWidth}, {-axisWidth, 5.0F, -axisWidth},
    yColor, {0.0F, 0.0F, 1.0F});
  appendQuad(
    {-axisWidth, axisY, -axisWidth}, {-axisWidth, axisY, axisWidth},
    {-axisWidth, 5.0F, axisWidth}, {-axisWidth, 5.0F, -axisWidth},
    yColor, {1.0F, 0.0F, 0.0F});

  gridIndexCount_ = static_cast<std::uint32_t>(indices.size()) - gridFirstIndex_;
  indexCount_ = static_cast<std::uint32_t>(kCubeIndices.size());

  const VkDeviceSize vertexSize =
    static_cast<VkDeviceSize>(vertices.size() * sizeof(Vertex));
  if (!uploadBuffer(vertices.data(), vertexSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                    "scene and editor grid vertex buffer", vertexBuffer_, vertexBufferMemory_)) {
    return false;
  }

  const VkDeviceSize indexSize =
    static_cast<VkDeviceSize>(indices.size() * sizeof(std::uint16_t));
  if (!uploadBuffer(indices.data(), indexSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                    "scene and editor grid index buffer", indexBuffer_, indexBufferMemory_)) {
    return false;
  }

  return true;
}


bool VulkanContext::ensureImportedMeshBuffers(const RenderInstance& instance) {
  if (!instance.mesh || instance.mesh->vertices.empty() || instance.mesh->indices.empty()) return false;

  auto& cached = importedMeshBuffers_[instance.entityId];
  if (cached.source == instance.mesh.get() &&
      cached.vertex != VK_NULL_HANDLE && cached.index != VK_NULL_HANDLE) {
    return true;
  }

  if (cached.vertex != VK_NULL_HANDLE || cached.index != VK_NULL_HANDLE) {
    vkDeviceWaitIdle(device_);
    if (cached.vertex != VK_NULL_HANDLE) vkDestroyBuffer(device_, cached.vertex, nullptr);
    if (cached.vertexMemory != VK_NULL_HANDLE) vkFreeMemory(device_, cached.vertexMemory, nullptr);
    if (cached.index != VK_NULL_HANDLE) vkDestroyBuffer(device_, cached.index, nullptr);
    if (cached.indexMemory != VK_NULL_HANDLE) vkFreeMemory(device_, cached.indexMemory, nullptr);
    cached = {};
  }

  static_assert(sizeof(MeshVertex) == sizeof(Vertex),
                "Imported mesh vertex layout must match the Vulkan pipeline vertex layout.");

  const VkDeviceSize vertexSize =
    static_cast<VkDeviceSize>(instance.mesh->vertices.size() * sizeof(MeshVertex));
  const VkDeviceSize indexSize =
    static_cast<VkDeviceSize>(instance.mesh->indices.size() * sizeof(std::uint32_t));

  const auto upload = [this](const void* source, VkDeviceSize size,
                             VkBufferUsageFlags finalUsage, const char* label,
                             VkBuffer& destination, VkDeviceMemory& destinationMemory) {
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      staging, stagingMemory)) return false;

    void* mapped = nullptr;
    if (!checkVk(vkMapMemory(device_, stagingMemory, 0, size, 0, &mapped),
                 "vkMapMemory(imported mesh staging)")) {
      vkDestroyBuffer(device_, staging, nullptr);
      vkFreeMemory(device_, stagingMemory, nullptr);
      return false;
    }
    std::memcpy(mapped, source, static_cast<std::size_t>(size));
    vkUnmapMemory(device_, stagingMemory);

    if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT | finalUsage,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, destination, destinationMemory)) {
      vkDestroyBuffer(device_, staging, nullptr);
      vkFreeMemory(device_, stagingMemory, nullptr);
      return false;
    }

    const bool copied = copyBuffer(staging, destination, size);
    vkDestroyBuffer(device_, staging, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    if (!copied) {
      if (destination != VK_NULL_HANDLE) vkDestroyBuffer(device_, destination, nullptr);
      if (destinationMemory != VK_NULL_HANDLE) vkFreeMemory(device_, destinationMemory, nullptr);
      destination = VK_NULL_HANDLE;
      destinationMemory = VK_NULL_HANDLE;
      std::cerr << "Failed to upload imported mesh " << label << ".\n";
      return false;
    }
    return true;
  };

  if (!upload(instance.mesh->vertices.data(), vertexSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
              "vertex buffer", cached.vertex, cached.vertexMemory)) {
    cached = {};
    return false;
  }
  if (!upload(instance.mesh->indices.data(), indexSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
              "index buffer", cached.index, cached.indexMemory)) {
    vkDestroyBuffer(device_, cached.vertex, nullptr);
    vkFreeMemory(device_, cached.vertexMemory, nullptr);
    cached = {};
    return false;
  }

  cached.source = instance.mesh.get();
  cached.indexCount = static_cast<std::uint32_t>(instance.mesh->indices.size());
  return true;
}

void VulkanContext::destroyImportedMeshBuffers() {
  if (device_ == VK_NULL_HANDLE) {
    importedMeshBuffers_.clear();
    return;
  }
  for (auto& [entityId, buffers] : importedMeshBuffers_) {
    (void)entityId;
    if (buffers.vertex != VK_NULL_HANDLE) vkDestroyBuffer(device_, buffers.vertex, nullptr);
    if (buffers.vertexMemory != VK_NULL_HANDLE) vkFreeMemory(device_, buffers.vertexMemory, nullptr);
    if (buffers.index != VK_NULL_HANDLE) vkDestroyBuffer(device_, buffers.index, nullptr);
    if (buffers.indexMemory != VK_NULL_HANDLE) vkFreeMemory(device_, buffers.indexMemory, nullptr);
  }
  importedMeshBuffers_.clear();
}

bool VulkanContext::createDrawDescriptorResources() {
  std::array<VkDescriptorSetLayoutBinding, 13> bindings{};
  bindings[0].binding = 0; bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  bindings[0].descriptorCount = 1; bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
  for (std::uint32_t binding = 1; binding < static_cast<std::uint32_t>(bindings.size()); ++binding) {
    bindings[binding].binding = binding;
    bindings[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[binding].descriptorCount = 1;
    bindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  }
  VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  layout.bindingCount = static_cast<std::uint32_t>(bindings.size()); layout.pBindings = bindings.data();
  if (!checkVk(vkCreateDescriptorSetLayout(device_, &layout, nullptr, &drawDescriptorSetLayout_),
               "vkCreateDescriptorSetLayout(draw data)")) return false;
  std::array<VkDescriptorPoolSize, 2> sizes{{
    {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8192},
    {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8192U * 12U}
  }};
  VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT; pool.maxSets = 8192;
  pool.poolSizeCount = static_cast<std::uint32_t>(sizes.size()); pool.pPoolSizes = sizes.data();
  if (!checkVk(vkCreateDescriptorPool(device_, &pool, nullptr, &drawDescriptorPool_),
               "vkCreateDescriptorPool(draw data)")) {
    vkDestroyDescriptorSetLayout(device_, drawDescriptorSetLayout_, nullptr);
    drawDescriptorSetLayout_ = VK_NULL_HANDLE; return false;
  }
  return true;
}

bool VulkanContext::ensureDrawUniformResources(std::uint64_t entityId) {
  if (drawUniformResources_.contains(entityId)) return true;
  if (drawDescriptorSetLayout_ == VK_NULL_HANDLE || drawDescriptorPool_ == VK_NULL_HANDLE ||
      shadowSampler_ == VK_NULL_HANDLE || shadowImageView_ == VK_NULL_HANDLE ||
      localSpotShadowImageView_ == VK_NULL_HANDLE ||
      localPointShadowImageView_ == VK_NULL_HANDLE ||
      defaultWhiteTexture_.view == VK_NULL_HANDLE || defaultNormalTexture_.view == VK_NULL_HANDLE ||
      environmentMap_.view == VK_NULL_HANDLE || irradianceMap_.view == VK_NULL_HANDLE ||
      prefilteredEnvironmentMap_.view == VK_NULL_HANDLE || brdfIntegrationLut_.view == VK_NULL_HANDLE) return false;

  DrawUniformResources resources;
  for (std::uint32_t frame = 0; frame < kFramesInFlight; ++frame) {
    if (!createBuffer(sizeof(DrawUniformData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      resources.buffers[frame], resources.memories[frame])) {
      for (std::uint32_t cleanup = 0; cleanup < kFramesInFlight; ++cleanup) {
        if (resources.buffers[cleanup] != VK_NULL_HANDLE) vkDestroyBuffer(device_, resources.buffers[cleanup], nullptr);
        if (resources.memories[cleanup] != VK_NULL_HANDLE) vkFreeMemory(device_, resources.memories[cleanup], nullptr);
      }
      return false;
    }
  }

  const std::array layouts{drawDescriptorSetLayout_, drawDescriptorSetLayout_};
  VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  allocation.descriptorPool = drawDescriptorPool_;
  allocation.descriptorSetCount = static_cast<std::uint32_t>(layouts.size());
  allocation.pSetLayouts = layouts.data();
  if (!checkVk(vkAllocateDescriptorSets(device_, &allocation, resources.descriptorSets.data()),
               "vkAllocateDescriptorSets(draw data)")) {
    for (std::uint32_t frame = 0; frame < kFramesInFlight; ++frame) {
      vkDestroyBuffer(device_, resources.buffers[frame], nullptr);
      vkFreeMemory(device_, resources.memories[frame], nullptr);
    }
    return false;
  }

  for (std::uint32_t frame = 0; frame < kFramesInFlight; ++frame) {
    VkDescriptorBufferInfo bufferInfo{};
    bufferInfo.buffer = resources.buffers[frame];
    bufferInfo.offset = 0;
    bufferInfo.range = sizeof(DrawUniformData);
    VkDescriptorImageInfo shadowInfo{};
    shadowInfo.sampler = shadowSampler_;
    shadowInfo.imageView = shadowImageView_;
    shadowInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    VkDescriptorImageInfo localSpotShadowInfo{};
    localSpotShadowInfo.sampler = shadowSampler_;
    localSpotShadowInfo.imageView = localSpotShadowImageView_;
    localSpotShadowInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    VkDescriptorImageInfo localPointShadowInfo{};
    localPointShadowInfo.sampler = shadowSampler_;
    localPointShadowInfo.imageView = localPointShadowImageView_;
    localPointShadowInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    const std::array<VkDescriptorImageInfo,9> fallbackInfos{{
      {defaultWhiteTexture_.sampler, defaultWhiteTexture_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {defaultNormalTexture_.sampler, defaultNormalTexture_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {defaultWhiteTexture_.sampler, defaultWhiteTexture_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {defaultWhiteTexture_.sampler, defaultWhiteTexture_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {defaultWhiteTexture_.sampler, defaultWhiteTexture_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {environmentMap_.sampler, environmentMap_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {irradianceMap_.sampler, irradianceMap_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {prefilteredEnvironmentMap_.sampler, prefilteredEnvironmentMap_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {brdfIntegrationLut_.sampler, brdfIntegrationLut_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
    }};
    std::array<VkWriteDescriptorSet,13> writes{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = resources.descriptorSets[frame];
    writes[0].dstBinding = 0;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[0].pBufferInfo = &bufferInfo;
    writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[1].dstSet = resources.descriptorSets[frame];
    writes[1].dstBinding = 1;
    writes[1].descriptorCount = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].pImageInfo = &shadowInfo;
    for (std::uint32_t texture = 0; texture < static_cast<std::uint32_t>(fallbackInfos.size()); ++texture) {
      writes[texture + 2U].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[texture + 2U].dstSet = resources.descriptorSets[frame];
      writes[texture + 2U].dstBinding = texture + 2U;
      writes[texture + 2U].descriptorCount = 1;
      writes[texture + 2U].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[texture + 2U].pImageInfo = &fallbackInfos[texture];
    }
    writes[11].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[11].dstSet = resources.descriptorSets[frame];
    writes[11].dstBinding = 11;
    writes[11].descriptorCount = 1;
    writes[11].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[11].pImageInfo = &localSpotShadowInfo;
    writes[12].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[12].dstSet = resources.descriptorSets[frame];
    writes[12].dstBinding = 12;
    writes[12].descriptorCount = 1;
    writes[12].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[12].pImageInfo = &localPointShadowInfo;
    vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
  }

  drawUniformResources_.emplace(entityId, std::move(resources));
  return true;
}

bool VulkanContext::createTextureFromRgba(std::vector<std::uint8_t> pixels,
                                             std::uint32_t width,
                                             std::uint32_t height,
                                             render::MaterialMipSemantic semantic,
                                             TextureResource& texture) {
  if (pixels.empty() || width == 0U || height == 0U ||
      commandPool_ == VK_NULL_HANDLE) return false;

  const VkFormat format = semantic == render::MaterialMipSemantic::SrgbColor
    ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
  render::Rgba8MipChain mipChain;
  std::string mipError;
  if (!render::buildRgba8MipChain(std::move(pixels),
                                  width, height, semantic, mipChain, &mipError)) {
    std::cerr << "Material texture mip generation failed: " << mipError << '\n';
    return false;
  }
  std::vector<std::uint8_t>().swap(pixels);

  const std::uint32_t mipLevels = static_cast<std::uint32_t>(mipChain.levels.size());
  const VkDeviceSize uploadBytes = static_cast<VkDeviceSize>(mipChain.pixels.size());
  if (mipLevels == 0U || uploadBytes == 0U ||
      uploadBytes > 512ULL * 1024ULL * 1024ULL) return false;

  VkBuffer stagingBuffer = VK_NULL_HANDLE;
  VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
  if (!createBuffer(uploadBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
      stagingBuffer, stagingMemory)) return false;

  void* mapped = nullptr;
  if (!checkVk(vkMapMemory(device_, stagingMemory, 0, uploadBytes, 0, &mapped),
               "vkMapMemory(material texture staging)")) {
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }
  std::memcpy(mapped, mipChain.pixels.data(), static_cast<std::size_t>(uploadBytes));
  vkUnmapMemory(device_, stagingMemory);

  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory imageMemory = VK_NULL_HANDLE;
  VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  imageInfo.imageType = VK_IMAGE_TYPE_2D;
  imageInfo.extent = {width, height, 1};
  imageInfo.mipLevels = mipLevels;
  imageInfo.arrayLayers = 1;
  imageInfo.format = format;
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!checkVk(vkCreateImage(device_, &imageInfo, nullptr, &image),
               "vkCreateImage(material texture)")) {
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }

  VkMemoryRequirements requirements{};
  vkGetImageMemoryRequirements(device_, image, &requirements);
  VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocation.allocationSize = requirements.size;
  try {
    allocation.memoryTypeIndex = findMemoryType(
      requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    vkDestroyImage(device_, image, nullptr);
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }

  if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &imageMemory),
               "vkAllocateMemory(material texture)") ||
      !checkVk(vkBindImageMemory(device_, image, imageMemory, 0),
               "vkBindImageMemory(material texture)")) {
    if (imageMemory != VK_NULL_HANDLE) vkFreeMemory(device_, imageMemory, nullptr);
    vkDestroyImage(device_, image, nullptr);
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }

  std::vector<VkBufferImageCopy> copyRegions;
  copyRegions.reserve(mipChain.levels.size());
  for (std::uint32_t mip = 0; mip < mipLevels; ++mip) {
    const auto& level = mipChain.levels[mip];
    VkBufferImageCopy copy{};
    copy.bufferOffset = static_cast<VkDeviceSize>(level.byteOffset);
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1};
    copy.imageExtent = {level.width, level.height, 1};
    copyRegions.push_back(copy);
  }

  VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
  VkCommandBufferAllocateInfo commandAllocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  commandAllocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  commandAllocation.commandPool = commandPool_;
  commandAllocation.commandBufferCount = 1;
  bool uploaded = checkVk(
    vkAllocateCommandBuffers(device_, &commandAllocation, &commandBuffer),
    "vkAllocateCommandBuffers(material texture)");

  if (uploaded) {
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    uploaded = checkVk(vkBeginCommandBuffer(commandBuffer, &begin),
                       "vkBeginCommandBuffer(material texture)");
  }

  if (uploaded) {
    VkImageMemoryBarrier toTransfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = image;
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                         0, nullptr, 0, nullptr, 1, &toTransfer);

    vkCmdCopyBufferToImage(commandBuffer, stagingBuffer, image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           static_cast<std::uint32_t>(copyRegions.size()),
                           copyRegions.data());

    VkImageMemoryBarrier toShader{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toShader.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toShader.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toShader.image = image;
    toShader.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
    toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                         0, nullptr, 0, nullptr, 1, &toShader);
    uploaded = checkVk(vkEndCommandBuffer(commandBuffer),
                       "vkEndCommandBuffer(material texture)");
  }

  if (uploaded) {
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commandBuffer;
    uploaded = checkVk(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE),
                       "vkQueueSubmit(material texture)");
    if (uploaded) {
      uploaded = checkVk(vkQueueWaitIdle(graphicsQueue_),
                         "vkQueueWaitIdle(material texture)");
    }
  }

  if (commandBuffer != VK_NULL_HANDLE) {
    vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
  }
  vkDestroyBuffer(device_, stagingBuffer, nullptr);
  vkFreeMemory(device_, stagingMemory, nullptr);
  if (!uploaded) {
    vkDestroyImage(device_, image, nullptr);
    vkFreeMemory(device_, imageMemory, nullptr);
    return false;
  }

  TextureResource created;
  created.image = image;
  created.memory = imageMemory;
  created.format = format;
  if (!createImageView(created.image, format, VK_IMAGE_ASPECT_COLOR_BIT,
                       created.view, mipLevels)) {
    destroyTextureResource(created);
    return false;
  }

  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sampler.magFilter = VK_FILTER_LINEAR;
  sampler.minFilter = VK_FILTER_LINEAR;
  sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler.anisotropyEnable = samplerAnisotropyEnabled_ ? VK_TRUE : VK_FALSE;
  sampler.maxAnisotropy = samplerAnisotropyEnabled_ ? maxSamplerAnisotropy_ : 1.0F;
  sampler.compareEnable = VK_FALSE;
  sampler.minLod = 0.0F;
  sampler.maxLod = static_cast<float>(mipLevels - 1U);
  sampler.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
  if (!checkVk(vkCreateSampler(device_, &sampler, nullptr, &created.sampler),
               "vkCreateSampler(material texture)")) {
    destroyTextureResource(created);
    return false;
  }

  texture = created;
  return true;
}

bool VulkanContext::createDefaultMaterialTextures() {
  constexpr std::array<std::uint8_t,4> white{{255,255,255,255}};
  constexpr std::array<std::uint8_t,4> normal{{128,128,255,255}};
  if(!createTextureFromRgba(std::vector<std::uint8_t>(white.begin(), white.end()), 1U, 1U,
                            render::MaterialMipSemantic::LinearData, defaultWhiteTexture_)) return false;
  if(!createTextureFromRgba(std::vector<std::uint8_t>(normal.begin(), normal.end()), 1U, 1U,
                            render::MaterialMipSemantic::NormalMap, defaultNormalTexture_)) {
    destroyTextureResource(defaultWhiteTexture_); return false;
  }
  return true;
}

void VulkanContext::destroyTextureResource(TextureResource& texture) {
  if(device_!=VK_NULL_HANDLE) {
    if(texture.sampler!=VK_NULL_HANDLE) vkDestroySampler(device_,texture.sampler,nullptr);
    if(texture.view!=VK_NULL_HANDLE) vkDestroyImageView(device_,texture.view,nullptr);
    if(texture.image!=VK_NULL_HANDLE) vkDestroyImage(device_,texture.image,nullptr);
    if(texture.memory!=VK_NULL_HANDLE) vkFreeMemory(device_,texture.memory,nullptr);
  }
  texture={};
}

const VulkanContext::TextureResource& VulkanContext::resolveMaterialTexture(
    const std::string& authoredPath,render::MaterialMipSemantic semantic,
    const TextureResource& fallback) {
  if(authoredPath.empty()) return fallback;
  std::filesystem::path authored;
  try { authored=std::filesystem::u8path(authoredPath); }
  catch(const std::exception&) { return fallback; }
  std::error_code error; std::filesystem::path resolved;
  if(authored.is_absolute()) {
    if(std::filesystem::is_regular_file(authored,error)&&!error) resolved=authored;
  } else {
    error.clear(); std::filesystem::path work=std::filesystem::current_path(error);
    if(error) work=executableDirectory();
    const std::array<std::filesystem::path,3> candidates{{work/authored,executableDirectory()/authored,
      work/"Assets"/"Textures"/authored}};
    for(const auto& candidate:candidates) {
      error.clear(); if(std::filesystem::is_regular_file(candidate,error)&&!error) { resolved=candidate; break; }
    }
  }
  if(resolved.empty()) {
    const std::string missing=authoredPath+"|semantic:"+
      std::to_string(static_cast<std::uint32_t>(semantic));
    if(failedMaterialTextures_.insert(missing).second)
      std::cerr<<"Material texture not found; using a fallback: "<<authoredPath<<'\n';
    return fallback;
  }
  error.clear(); const auto canonical=std::filesystem::weakly_canonical(resolved,error);
  if(!error) resolved=canonical;
  const std::string key=resolved.generic_string()+"|semantic:"+
    std::to_string(static_cast<std::uint32_t>(semantic));
  const auto existing=materialTextureCache_.find(key);
  if(existing!=materialTextureCache_.end()) return existing->second;

  std::uint32_t width=0,height=0; std::vector<std::uint8_t> pixels;
  if(!decodeWicImageRgba(resolved,width,height,pixels)) {
    if(failedMaterialTextures_.insert(key).second)
      std::cerr<<"Texture decode failed; using a fallback: "<<resolved.string()<<'\n';
    return fallback;
  }
  TextureResource texture;
  if(!createTextureFromRgba(std::move(pixels),width,height,semantic,texture)) {
    if(failedMaterialTextures_.insert(key).second)
      std::cerr<<"Texture upload failed; using a fallback: "<<resolved.string()<<'\n';
    return fallback;
  }
  auto result=materialTextureCache_.emplace(key,std::move(texture));
  if(!result.second) destroyTextureResource(texture);
  return result.first->second;
}

void VulkanContext::destroyMaterialTextures() {
  for(auto& [key,texture]:materialTextureCache_) { (void)key; destroyTextureResource(texture); }
  materialTextureCache_.clear(); failedMaterialTextures_.clear();
  destroyTextureResource(defaultNormalTexture_); destroyTextureResource(defaultWhiteTexture_);
}

bool VulkanContext::createIblTexture(const std::vector<glm::vec4>& pixels,
                                        std::uint32_t width,
                                        std::uint32_t height,
                                        std::uint32_t layers,
                                        std::uint32_t mipLevels,
                                        bool cube,
                                        TextureResource& texture) {
  texture = {};
  if (pixels.empty() || width == 0U || height == 0U || layers == 0U ||
      mipLevels == 0U || (cube && (layers != 6U || width != height)) ||
      (!cube && layers != 1U) || commandPool_ == VK_NULL_HANDLE ||
      (hdrFormat_ != VK_FORMAT_R16G16B16A16_SFLOAT &&
       hdrFormat_ != VK_FORMAT_R32G32B32A32_SFLOAT)) return false;

  std::vector<VkDeviceSize> mipOffsets(mipLevels);
  VkDeviceSize texelCount = 0;
  for (std::uint32_t mip = 0; mip < mipLevels; ++mip) {
    mipOffsets[mip] = texelCount;
    texelCount += static_cast<VkDeviceSize>(std::max(1U, width >> mip)) *
                  std::max(1U, height >> mip) * layers;
  }
  if (texelCount != pixels.size()) return false;

  const VkDeviceSize bytesPerPixel =
    hdrFormat_ == VK_FORMAT_R16G16B16A16_SFLOAT ? 8U : 16U;
  const VkDeviceSize uploadBytes = texelCount * bytesPerPixel;
  if (uploadBytes == 0U || uploadBytes > 512ULL * 1024ULL * 1024ULL) return false;

  std::vector<std::uint8_t> uploadData;
  try {
    uploadData.resize(static_cast<std::size_t>(uploadBytes));
  } catch (const std::bad_alloc&) {
    std::cerr << "Not enough memory to stage the IBL texture.\n";
    return false;
  }
  if (hdrFormat_ == VK_FORMAT_R16G16B16A16_SFLOAT) {
    auto* halfData = reinterpret_cast<std::uint16_t*>(uploadData.data());
    for (std::size_t i = 0; i < pixels.size(); ++i) {
      halfData[i * 4U + 0U] = floatToHalf(pixels[i].r);
      halfData[i * 4U + 1U] = floatToHalf(pixels[i].g);
      halfData[i * 4U + 2U] = floatToHalf(pixels[i].b);
      halfData[i * 4U + 3U] = floatToHalf(pixels[i].a);
    }
  } else {
    std::memcpy(uploadData.data(), pixels.data(), static_cast<std::size_t>(uploadBytes));
  }

  VkBuffer staging = VK_NULL_HANDLE;
  VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
  if (!createBuffer(uploadBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
      staging, stagingMemory)) return false;
  void* mapped = nullptr;
  if (!checkVk(vkMapMemory(device_, stagingMemory, 0, uploadBytes, 0, &mapped),
               "vkMapMemory(IBL staging)")) {
    vkDestroyBuffer(device_, staging, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }
  std::memcpy(mapped, uploadData.data(), static_cast<std::size_t>(uploadBytes));
  vkUnmapMemory(device_, stagingMemory);

  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory imageMemory = VK_NULL_HANDLE;
  VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  imageInfo.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
  imageInfo.imageType = VK_IMAGE_TYPE_2D;
  imageInfo.extent = {width, height, 1};
  imageInfo.mipLevels = mipLevels;
  imageInfo.arrayLayers = layers;
  imageInfo.format = hdrFormat_;
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!checkVk(vkCreateImage(device_, &imageInfo, nullptr, &image), "vkCreateImage(IBL)")) {
    vkDestroyBuffer(device_, staging, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }
  VkMemoryRequirements requirements{};
  vkGetImageMemoryRequirements(device_, image, &requirements);
  VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocation.allocationSize = requirements.size;
  try {
    allocation.memoryTypeIndex = findMemoryType(requirements.memoryTypeBits,
                                                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  } catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    vkDestroyImage(device_, image, nullptr);
    vkDestroyBuffer(device_, staging, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }
  if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &imageMemory),
               "vkAllocateMemory(IBL)") ||
      !checkVk(vkBindImageMemory(device_, image, imageMemory, 0), "vkBindImageMemory(IBL)")) {
    if (imageMemory != VK_NULL_HANDLE) vkFreeMemory(device_, imageMemory, nullptr);
    vkDestroyImage(device_, image, nullptr);
    vkDestroyBuffer(device_, staging, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    return false;
  }

  std::vector<VkBufferImageCopy> regions;
  regions.reserve(static_cast<std::size_t>(mipLevels) * layers);
  for (std::uint32_t mip = 0; mip < mipLevels; ++mip) {
    const std::uint32_t mipWidth = std::max(1U, width >> mip);
    const std::uint32_t mipHeight = std::max(1U, height >> mip);
    const VkDeviceSize layerTexels = static_cast<VkDeviceSize>(mipWidth) * mipHeight;
    for (std::uint32_t layer = 0; layer < layers; ++layer) {
      VkBufferImageCopy region{};
      region.bufferOffset = (mipOffsets[mip] + layerTexels * layer) * bytesPerPixel;
      region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1};
      region.imageExtent = {mipWidth, mipHeight, 1};
      regions.push_back(region);
    }
  }

  VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
  VkCommandBufferAllocateInfo commandAllocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  commandAllocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  commandAllocation.commandPool = commandPool_;
  commandAllocation.commandBufferCount = 1;
  bool uploaded = checkVk(vkAllocateCommandBuffers(device_, &commandAllocation, &commandBuffer),
                          "vkAllocateCommandBuffers(IBL)");
  if (uploaded) {
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    uploaded = checkVk(vkBeginCommandBuffer(commandBuffer, &begin), "vkBeginCommandBuffer(IBL)");
  }
  if (uploaded) {
    VkImageMemoryBarrier toTransfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = image;
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, layers};
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
                         1, &toTransfer);
    vkCmdCopyBufferToImage(commandBuffer, staging, image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           static_cast<std::uint32_t>(regions.size()), regions.data());
    VkImageMemoryBarrier toShader{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toShader.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toShader.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toShader.image = image;
    toShader.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, layers};
    toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                         1, &toShader);
    uploaded = checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer(IBL)");
  }
  if (uploaded) {
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commandBuffer;
    uploaded = checkVk(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE),
                       "vkQueueSubmit(IBL)");
    if (uploaded) uploaded = checkVk(vkQueueWaitIdle(graphicsQueue_), "vkQueueWaitIdle(IBL)");
  }
  if (commandBuffer != VK_NULL_HANDLE) vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
  vkDestroyBuffer(device_, staging, nullptr);
  vkFreeMemory(device_, stagingMemory, nullptr);
  if (!uploaded) {
    vkDestroyImage(device_, image, nullptr);
    vkFreeMemory(device_, imageMemory, nullptr);
    return false;
  }

  VkImageView view = VK_NULL_HANDLE;
  VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  viewInfo.image = image;
  viewInfo.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
  viewInfo.format = hdrFormat_;
  viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, layers};
  if (!checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &view), "vkCreateImageView(IBL)")) {
    vkDestroyImage(device_, image, nullptr);
    vkFreeMemory(device_, imageMemory, nullptr);
    return false;
  }

  VkSampler samplerHandle = VK_NULL_HANDLE;
  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sampler.magFilter = VK_FILTER_LINEAR;
  sampler.minFilter = VK_FILTER_LINEAR;
  sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.anisotropyEnable = VK_FALSE;
  sampler.maxAnisotropy = 1.0F;
  sampler.compareEnable = VK_FALSE;
  sampler.minLod = 0.0F;
  sampler.maxLod = static_cast<float>(mipLevels - 1U);
  sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
  if (!checkVk(vkCreateSampler(device_, &sampler, nullptr, &samplerHandle), "vkCreateSampler(IBL)")) {
    vkDestroyImageView(device_, view, nullptr);
    vkDestroyImage(device_, image, nullptr);
    vkFreeMemory(device_, imageMemory, nullptr);
    return false;
  }
  texture.image = image;
  texture.memory = imageMemory;
  texture.view = view;
  texture.sampler = samplerHandle;
  texture.format = hdrFormat_;
  return true;
}

bool VulkanContext::createDefaultIblResources(render::IblQualityPreset quality) {
  render::PhysicalAtmosphereSettings atmosphereSettings;
  atmosphereSettings.sunDirection = glm::normalize(glm::vec3(0.45F, 0.80F, 0.38F));
  atmosphereSettings.turbidity = 2.2F;

  render::RadianceHdrImage sky;
  render::IblCpuMaps maps;
  const render::IblGenerationSettings iblSettings = render::iblSettingsForQuality(quality);

  std::string generationError;
  const bool generated = render::generatePhysicalAtmosphereSky(
    sky, atmosphereSettings, &generationError) &&
    render::generateIblCpuMaps(sky, maps, iblSettings, &generationError);

  TextureResource newEnvironment, newIrradiance, newPrefiltered, newBrdf;
  bool created = false;
  if (generated) {
    created =
      createIblTexture(maps.environmentFaces, maps.environmentSize, maps.environmentSize,
                       6, 1, true, newEnvironment) &&
      createIblTexture(maps.irradianceFaces, maps.irradianceSize, maps.irradianceSize,
                       6, 1, true, newIrradiance) &&
      createIblTexture(maps.prefilteredFaces, maps.prefilteredSize, maps.prefilteredSize,
                       6, maps.prefilteredMipLevels, true, newPrefiltered) &&
      createIblTexture(maps.brdfLut, maps.brdfSize, maps.brdfSize, 1, 1, false, newBrdf);
  }

  if (!created) {
    destroyTextureResource(newBrdf);
    destroyTextureResource(newPrefiltered);
    destroyTextureResource(newIrradiance);
    destroyTextureResource(newEnvironment);

    const bool hasPreviousIbl = environmentMap_.image != VK_NULL_HANDLE &&
      irradianceMap_.image != VK_NULL_HANDLE &&
      prefilteredEnvironmentMap_.image != VK_NULL_HANDLE &&
      brdfIntegrationLut_.image != VK_NULL_HANDLE;
    if (hasPreviousIbl) {
      std::cerr << "Physical atmosphere IBL regeneration failed; keeping the previous environment: "
                << generationError << '\n';
      return true;
    }

    std::cerr << "Physical atmosphere IBL unavailable; using a neutral environment: "
              << generationError << '\n';
    const std::vector<glm::vec4> neutralEnvironment(
      6U, glm::vec4(0.035F, 0.035F, 0.035F, 1.0F));
    const std::vector<glm::vec4> neutralIrradiance(
      6U, glm::vec4(0.11F, 0.11F, 0.11F, 1.0F));
    const std::vector<glm::vec4> neutralBrdf{{1.0F, 0.0F, 0.0F, 1.0F}};
    created =
      createIblTexture(neutralEnvironment, 1, 1, 6, 1, true, newEnvironment) &&
      createIblTexture(neutralIrradiance, 1, 1, 6, 1, true, newIrradiance) &&
      createIblTexture(neutralEnvironment, 1, 1, 6, 1, true, newPrefiltered) &&
      createIblTexture(neutralBrdf, 1, 1, 1, 1, false, newBrdf);
    if (!created) {
      destroyTextureResource(newBrdf);
      destroyTextureResource(newPrefiltered);
      destroyTextureResource(newIrradiance);
      destroyTextureResource(newEnvironment);
      return false;
    }
  }

  if (!checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(default IBL replacement)")) {
    destroyTextureResource(newBrdf);
    destroyTextureResource(newPrefiltered);
    destroyTextureResource(newIrradiance);
    destroyTextureResource(newEnvironment);
    return false;
  }

  destroyTextureResource(brdfIntegrationLut_);
  destroyTextureResource(prefilteredEnvironmentMap_);
  destroyTextureResource(irradianceMap_);
  destroyTextureResource(environmentMap_);
  environmentMap_ = newEnvironment;
  irradianceMap_ = newIrradiance;
  prefilteredEnvironmentMap_ = newPrefiltered;
  brdfIntegrationLut_ = newBrdf;
  environmentLoaded_ = false;
  environmentIblQuality_ = quality;
  environmentIblQualityValid_ = true;
  environmentTimestampValid_ = false;
  resolvedEnvironmentIblQualityValid_ = false;
  environmentResolvedPath_.clear();

  if (generated) {
    std::cout << "Generated physical Rayleigh/Mie sky and diffuse/specular IBL environment.\n";
  }
  return true;
}

void VulkanContext::destroyIblTextures() {
  destroyTextureResource(brdfIntegrationLut_);
  destroyTextureResource(prefilteredEnvironmentMap_);
  destroyTextureResource(irradianceMap_);
  destroyTextureResource(environmentMap_);
  environmentLoaded_ = false;
  environmentTimestampValid_ = false;
  environmentResolvedPath_.clear();
}

bool VulkanContext::ensureEnvironmentIbl(
    const std::filesystem::path& requestedPath,
    render::IblQualityPreset quality) {
  const auto probeNow = std::chrono::steady_clock::now();
  if (requestedPath == lastEnvironmentRequestedPath_ &&
      quality == lastEnvironmentProbeQuality_ &&
      probeNow < nextEnvironmentFileProbe_) {
    return true;
  }
  lastEnvironmentRequestedPath_ = requestedPath;
  lastEnvironmentProbeQuality_ = quality;
  nextEnvironmentFileProbe_ = probeNow + std::chrono::seconds(1);

  const auto restorePhysicalAtmosphere = [this, quality]() {
    if (!environmentLoaded_ && environmentIblQualityValid_ &&
        environmentIblQuality_ == quality) {
      return true;
    }
    return createDefaultIblResources(quality);
  };

  if (requestedPath.empty()) {
    failedEnvironmentPath_.clear();
    environmentTimestampValid_ = false;
    resolvedEnvironmentIblQualityValid_ = false;
    environmentResolvedPath_.clear();
    return restorePhysicalAtmosphere();
  }

  std::error_code error;
  std::filesystem::path environmentPath = requestedPath;
  if (!environmentPath.is_absolute()) {
    const auto workingDirectory = std::filesystem::current_path(error);
    const auto base = error ? executableDirectory() : workingDirectory;
    const std::array<std::filesystem::path, 2> candidates{{
      base / environmentPath,
      executableDirectory() / environmentPath
    }};
    environmentPath.clear();
    for (const auto& candidate : candidates) {
      error.clear();
      if (std::filesystem::is_regular_file(candidate, error) && !error) {
        environmentPath = candidate;
        break;
      }
    }
  }

  if (environmentPath.empty()) {
    if (failedEnvironmentPath_ != requestedPath) {
      std::cerr << "HDR environment not found: " << requestedPath.string()
                << ". Restoring the physical atmosphere IBL.\n";
      failedEnvironmentPath_ = requestedPath;
    }
    return restorePhysicalAtmosphere();
  }

  error.clear();
  if (!std::filesystem::is_regular_file(environmentPath, error) || error) {
    if (failedEnvironmentPath_ != requestedPath) {
      std::cerr << "HDR environment is not a readable file: " << requestedPath.string()
                << ". Restoring the physical atmosphere IBL.\n";
      failedEnvironmentPath_ = requestedPath;
    }
    return restorePhysicalAtmosphere();
  }
  failedEnvironmentPath_.clear();

  error.clear();
  const auto timestamp = std::filesystem::last_write_time(environmentPath, error);
  if (error) {
    std::cerr << "Could not read HDR environment modification time: "
              << environmentPath.string() << '\n';
    return restorePhysicalAtmosphere();
  }
  error.clear();
  const auto canonical = std::filesystem::weakly_canonical(environmentPath, error);
  if (!error) environmentPath = canonical;
  if (environmentTimestampValid_ && environmentResolvedPath_ == environmentPath &&
      environmentTimestamp_ == timestamp && resolvedEnvironmentIblQualityValid_ &&
      resolvedEnvironmentIblQuality_ == quality) {
    return true;
  }

  render::RadianceHdrImage source;
  std::string importError;
  if (!render::loadRadianceHdr(environmentPath, source, &importError)) {
    std::cerr << "HDR environment import failed; restoring physical atmosphere IBL: "
              << importError << '\n';
    const bool restored = restorePhysicalAtmosphere();
    if (restored) {
      environmentTimestamp_ = timestamp;
      environmentResolvedPath_ = environmentPath;
      environmentTimestampValid_ = true;
      resolvedEnvironmentIblQuality_ = quality;
      resolvedEnvironmentIblQualityValid_ = true;
    }
    return restored;
  }

  render::IblCpuMaps maps;
  const render::IblGenerationSettings settings = render::iblSettingsForQuality(quality);
  if (!render::generateIblCpuMaps(source, maps, settings, &importError)) {
    std::cerr << "HDR environment convolution failed; restoring physical atmosphere IBL: "
              << importError << '\n';
    const bool restored = restorePhysicalAtmosphere();
    if (restored) {
      environmentTimestamp_ = timestamp;
      environmentResolvedPath_ = environmentPath;
      environmentTimestampValid_ = true;
      resolvedEnvironmentIblQuality_ = quality;
      resolvedEnvironmentIblQualityValid_ = true;
    }
    return restored;
  }

  TextureResource newEnvironment, newIrradiance, newPrefiltered, newBrdf;
  const bool created =
    createIblTexture(maps.environmentFaces, maps.environmentSize, maps.environmentSize,
                     6, 1, true, newEnvironment) &&
    createIblTexture(maps.irradianceFaces, maps.irradianceSize, maps.irradianceSize,
                     6, 1, true, newIrradiance) &&
    createIblTexture(maps.prefilteredFaces, maps.prefilteredSize, maps.prefilteredSize,
                     6, maps.prefilteredMipLevels, true, newPrefiltered) &&
    createIblTexture(maps.brdfLut, maps.brdfSize, maps.brdfSize, 1, 1, false, newBrdf);
  if (!created) {
    destroyTextureResource(newBrdf);
    destroyTextureResource(newPrefiltered);
    destroyTextureResource(newIrradiance);
    destroyTextureResource(newEnvironment);
    std::cerr << "Could not upload the generated HDR environment to the GPU; keeping the previous IBL.\n";
    environmentTimestamp_ = timestamp;
    environmentResolvedPath_ = environmentPath;
    environmentTimestampValid_ = true;
    resolvedEnvironmentIblQuality_ = quality;
    resolvedEnvironmentIblQualityValid_ = true;
    return true;
  }
  if (!checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(IBL replacement)")) {
    destroyTextureResource(newBrdf);
    destroyTextureResource(newPrefiltered);
    destroyTextureResource(newIrradiance);
    destroyTextureResource(newEnvironment);
    return false;
  }

  destroyTextureResource(brdfIntegrationLut_);
  destroyTextureResource(prefilteredEnvironmentMap_);
  destroyTextureResource(irradianceMap_);
  destroyTextureResource(environmentMap_);
  environmentMap_ = newEnvironment;
  irradianceMap_ = newIrradiance;
  prefilteredEnvironmentMap_ = newPrefiltered;
  brdfIntegrationLut_ = newBrdf;
  environmentLoaded_ = true;
  environmentIblQuality_ = quality;
  environmentIblQualityValid_ = true;
  environmentTimestamp_ = timestamp;
  environmentResolvedPath_ = environmentPath;
  environmentTimestampValid_ = true;
  resolvedEnvironmentIblQuality_ = quality;
  resolvedEnvironmentIblQualityValid_ = true;
  std::cout << "Loaded HDR environment and generated diffuse/specular IBL: "
            << environmentPath.string() << '\n';
  return true;
}

bool VulkanContext::updateDrawTextureDescriptors(const RenderInstance& instance,std::uint32_t frameIndex) {
  const auto found=drawUniformResources_.find(instance.entityId);
  if(found==drawUniformResources_.end()||frameIndex>=kFramesInFlight) return false;
  const std::array<const TextureResource*,9> textures{{
    &resolveMaterialTexture(instance.material.baseColorTexture,
      render::MaterialMipSemantic::SrgbColor,defaultWhiteTexture_),
    &resolveMaterialTexture(instance.material.normalTexture,
      render::MaterialMipSemantic::NormalMap,defaultNormalTexture_),
    &resolveMaterialTexture(instance.material.metallicRoughnessTexture,
      render::MaterialMipSemantic::MetallicRoughness,defaultWhiteTexture_),
    &resolveMaterialTexture(instance.material.occlusionTexture,
      render::MaterialMipSemantic::LinearData,defaultWhiteTexture_),
    &resolveMaterialTexture(instance.material.emissiveTexture,
      render::MaterialMipSemantic::SrgbColor,defaultWhiteTexture_),
    &environmentMap_, &irradianceMap_, &prefilteredEnvironmentMap_, &brdfIntegrationLut_
  }};
  std::array<VkDescriptorImageInfo,9> infos{}; std::array<VkWriteDescriptorSet,9> writes{};
  for(std::uint32_t i=0;i<static_cast<std::uint32_t>(textures.size());++i) {
    infos[i].sampler=textures[i]->sampler; infos[i].imageView=textures[i]->view;
    infos[i].imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet=found->second.descriptorSets[frameIndex]; writes[i].dstBinding=i+2U;
    writes[i].descriptorCount=1; writes[i].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[i].pImageInfo=&infos[i];
  }
  vkUpdateDescriptorSets(device_,static_cast<std::uint32_t>(writes.size()),writes.data(),0,nullptr);
  return true;
}

bool VulkanContext::updateDrawUniform(const RenderInstance& instance,
                                      std::uint32_t frameIndex) {
  const auto found = drawUniformResources_.find(instance.entityId);
  if (found == drawUniformResources_.end() || frameIndex >= kFramesInFlight) return false;

  DrawUniformData data;
  data.model = instance.model;
  data.baseColor = instance.material.baseColor;
  data.materialParams = {
    std::clamp(instance.material.metallic, 0.0F, 1.0F),
    std::clamp(instance.material.roughness, 0.04F, 1.0F),
    std::clamp(instance.material.ambientOcclusion, 0.0F, 1.0F),
    static_cast<float>(instance.material.shadingModel)
  };
  data.emissiveData = glm::vec4(instance.material.emissiveColor,
                                instance.material.emissiveStrength);
  data.surfaceParams = {
    std::clamp(instance.material.clearcoat, 0.0F, 1.0F),
    std::clamp(instance.material.clearcoatRoughness, 0.04F, 1.0F),
    std::clamp(instance.material.wetness, 0.0F, 1.0F),
    std::clamp(instance.material.dustAmount, 0.0F, 1.0F)
  };
  data.lightDirectionIntensity = glm::vec4(
    instance.directionalLight.direction, instance.directionalLight.intensity);
  data.lightColor = glm::vec4(instance.directionalLight.color, instance.directionalLight.castShadows ? 1.0F : 0.0F);
  data.cameraPosition = glm::vec4(camera_.position(), 1.0F);
  data.cameraForward = glm::vec4(camera_.forward(), instance.receiveShadows ? 1.0F : 0.0F);
  data.lightViewProjection = shadowViewProjections_;
  data.shadowCascadeSplits = shadowCascadeSplits_;
  data.shadowCascadeTexelWorldSize = shadowCascadeTexelWorldSize_;
  data.shadowSettings = {shadowSettings_.cascadeBlend, shadowSettings_.depthBias,
                         shadowSettings_.normalBias,
                         shadowSettings_.debugCascadeColors ? 1.0F : 0.0F};
  data.shadowFilterSettings = {
    static_cast<float>(shadowSettings_.filter),
    static_cast<float>(shadowSettings_.pcfRadius),
    shadowSettings_.pcssLightSize,
    static_cast<float>(shadowSettings_.pcssBlockerSamples)
  };
  data.shadowQualitySettings = {
    static_cast<float>(shadowSettings_.pcssFilterSamples),
    static_cast<float>(shadowSettings_.localPcfRadius), 0.0F, 0.0F
  };
  data.environmentSettings = {
    environmentIntensity_, environmentRotationRadians_, 0.0F, 0.0F
  };
  const std::size_t localLightCount = instance.localLights
    ? (std::min)(instance.localLights->size(), kMaxLocalLights) : 0U;
  data.localLightSettings.x = static_cast<float>(localLightCount);
  data.localSpotShadowViewProjection = localSpotShadowViewProjections_;
  data.localPointShadowViewProjection = localPointShadowViewProjections_;
  constexpr float degreesToRadians = 0.01745329251994329577F;
  for (std::size_t index = 0; index < localLightCount; ++index) {
    const auto& light = (*instance.localLights)[index];
    auto& uniform = data.localLights[index];
    uniform.positionRange = glm::vec4(light.position, light.range);
    uniform.colorIntensity = glm::vec4(light.color, light.intensity);
    uniform.directionOuterCos = glm::vec4(
      light.direction, std::cos(light.outerConeDegrees * degreesToRadians));
    const std::int32_t shadowIndex = light.type == LocalLightType::Spot
      ? localSpotShadowIndices_[index] : localPointShadowIndices_[index];
    uniform.typeInnerCos = glm::vec4(
      static_cast<float>(light.type),
      std::cos(light.innerConeDegrees * degreesToRadians),
      static_cast<float>(shadowIndex),
      light.castShadows && shadowIndex >= 0 ? 1.0F : 0.0F);
  }

  void* mapped = nullptr;
  if (!checkVk(vkMapMemory(device_, found->second.memories[frameIndex], 0,
                           sizeof(DrawUniformData), 0, &mapped),
               "vkMapMemory(draw uniform)")) return false;
  std::memcpy(mapped, &data, sizeof(DrawUniformData));
  vkUnmapMemory(device_, found->second.memories[frameIndex]);
  return true;
}

void VulkanContext::destroyDrawUniformResources(std::uint64_t entityId) {
  const auto found = drawUniformResources_.find(entityId);
  if (found == drawUniformResources_.end()) return;

  if (device_ != VK_NULL_HANDLE && drawDescriptorPool_ != VK_NULL_HANDLE &&
      found->second.descriptorSets[0] != VK_NULL_HANDLE) {
    vkFreeDescriptorSets(device_, drawDescriptorPool_, kFramesInFlight,
                         found->second.descriptorSets.data());
  }
  if (device_ != VK_NULL_HANDLE) {
    for (std::uint32_t frame = 0; frame < kFramesInFlight; ++frame) {
      if (found->second.buffers[frame] != VK_NULL_HANDLE)
        vkDestroyBuffer(device_, found->second.buffers[frame], nullptr);
      if (found->second.memories[frame] != VK_NULL_HANDLE)
        vkFreeMemory(device_, found->second.memories[frame], nullptr);
    }
  }
  drawUniformResources_.erase(found);
}

void VulkanContext::destroyAllDrawUniformResources() {
  while (!drawUniformResources_.empty()) {
    destroyDrawUniformResources(drawUniformResources_.begin()->first);
  }
}

bool VulkanContext::createSwapchain(GLFWwindow* window) {
  const auto support = querySwapchainSupport(physicalDevice_, surface_);
  if (support.formats.empty() || support.presentModes.empty()) {
    std::cerr << "The selected GPU has no usable surface formats or present modes.\n";
    return false;
  }

  const auto surfaceFormat = chooseSurfaceFormat(support.formats);
  const auto presentMode = choosePresentMode(support.presentModes);
  const auto extent = chooseExtent(support.capabilities, window);
  std::uint32_t imageCount = support.capabilities.minImageCount + 1;
  if (support.capabilities.maxImageCount > 0 && imageCount > support.capabilities.maxImageCount) {
    imageCount = support.capabilities.maxImageCount;
  }

  if ((support.capabilities.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) == 0) {
    std::cerr << "The selected surface does not support color-attachment swapchain images.\n";
    return false;
  }

  VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  info.surface = surface_;
  info.minImageCount = imageCount;
  info.imageFormat = surfaceFormat.format;
  info.imageColorSpace = surfaceFormat.colorSpace;
  info.imageExtent = extent;
  info.imageArrayLayers = 1;
  info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

  const std::array queueFamilies{graphicsFamily_, presentFamily_};
  if (graphicsFamily_ != presentFamily_) {
    info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
    info.queueFamilyIndexCount = static_cast<std::uint32_t>(queueFamilies.size());
    info.pQueueFamilyIndices = queueFamilies.data();
  } else {
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  }

  info.preTransform = support.capabilities.currentTransform;
  info.compositeAlpha = chooseCompositeAlpha(support.capabilities.supportedCompositeAlpha);
  info.presentMode = presentMode;
  info.clipped = VK_TRUE;

  if (!checkVk(vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_), "vkCreateSwapchainKHR")) return false;
  if (!checkVk(vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, nullptr), "vkGetSwapchainImagesKHR")) return false;

  swapchainImages_.resize(imageCount);
  if (!checkVk(vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, swapchainImages_.data()),
               "vkGetSwapchainImagesKHR")) return false;
  swapchainImageFormat_ = surfaceFormat.format;
  swapchainIsSrgb_ = surfaceFormat.format == VK_FORMAT_B8G8R8A8_SRGB ||
                     surfaceFormat.format == VK_FORMAT_R8G8B8A8_SRGB ||
                     surfaceFormat.format == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
  swapchainExtent_ = extent;
  return true;
}

bool VulkanContext::createImageView(VkImage image, VkFormat format, VkImageAspectFlags aspect,
                                    VkImageView& view, std::uint32_t mipLevels) {
  VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  info.image = image;
  info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  info.format = format;
  info.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                     VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
  info.subresourceRange.aspectMask = aspect;
  info.subresourceRange.baseMipLevel = 0;
  info.subresourceRange.levelCount = mipLevels;
  info.subresourceRange.baseArrayLayer = 0;
  info.subresourceRange.layerCount = 1;
  return checkVk(vkCreateImageView(device_, &info, nullptr, &view), "vkCreateImageView");
}

bool VulkanContext::createImageViews() {
  swapchainImageViews_.resize(swapchainImages_.size(), VK_NULL_HANDLE);
  for (std::size_t i = 0; i < swapchainImages_.size(); ++i) {
    if (!createImageView(swapchainImages_[i], swapchainImageFormat_,
                         VK_IMAGE_ASPECT_COLOR_BIT, swapchainImageViews_[i])) return false;
  }
  return true;
}

VkFormat VulkanContext::findDepthFormat() const {
  constexpr std::array candidates{
    VK_FORMAT_D32_SFLOAT,
    VK_FORMAT_D32_SFLOAT_S8_UINT,
    VK_FORMAT_D24_UNORM_S8_UINT
  };
  for (const auto format : candidates) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physicalDevice_, format, &properties);
    constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                               VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((properties.optimalTilingFeatures & required) == required) {
      return format;
    }
  }
  return VK_FORMAT_UNDEFINED;
}

bool VulkanContext::createDepthResources() {
  depthFormat_ = findDepthFormat();
  if (depthFormat_ == VK_FORMAT_UNDEFINED) {
    std::cerr << "No supported depth attachment format was found.\n";
    return false;
  }

  const std::size_t count = swapchainImages_.size();
  depthImages_.resize(count, VK_NULL_HANDLE);
  depthImageMemories_.resize(count, VK_NULL_HANDLE);
  depthImageViews_.resize(count, VK_NULL_HANDLE);

  for (std::size_t i = 0; i < count; ++i) {
    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.extent = {swapchainExtent_.width, swapchainExtent_.height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.format = depthFormat_;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (!checkVk(vkCreateImage(device_, &imageInfo, nullptr, &depthImages_[i]), "vkCreateImage(depth)")) return false;

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, depthImages_[i], &requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    try {
      allocation.memoryTypeIndex = findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    } catch (const std::exception& error) {
      std::cerr << error.what() << '\n';
      return false;
    }

    if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &depthImageMemories_[i]),
                 "vkAllocateMemory(depth)")) return false;
    if (!checkVk(vkBindImageMemory(device_, depthImages_[i], depthImageMemories_[i], 0),
                 "vkBindImageMemory(depth)")) return false;
    if (!createImageView(depthImages_[i], depthFormat_, VK_IMAGE_ASPECT_DEPTH_BIT, depthImageViews_[i])) return false;
  }
  return true;
}

VkFormat VulkanContext::findHdrFormat() const {
  constexpr std::array candidates{VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT};
  for (const auto format : candidates) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physicalDevice_, format, &properties);
    constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
      VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((properties.optimalTilingFeatures & required) == required) return format;
  }
  return VK_FORMAT_UNDEFINED;
}

bool VulkanContext::createHdrResources() {
  hdrFormat_ = findHdrFormat();
  if (hdrFormat_ == VK_FORMAT_UNDEFINED) {
    std::cerr << "No sampled floating-point color attachment format is available for HDR.\n";
    return false;
  }
  const std::size_t count = swapchainImages_.size();
  hdrImages_.assign(count, VK_NULL_HANDLE);
  hdrImageMemories_.assign(count, VK_NULL_HANDLE);
  hdrImageViews_.assign(count, VK_NULL_HANDLE);
  for (std::size_t i = 0; i < count; ++i) {
    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.extent = {swapchainExtent_.width, swapchainExtent_.height, 1};
    imageInfo.mipLevels = 1; imageInfo.arrayLayers = 1;
    imageInfo.format = hdrFormat_; imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT; imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (!checkVk(vkCreateImage(device_, &imageInfo, nullptr, &hdrImages_[i]), "vkCreateImage(HDR)")) return false;
    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, hdrImages_[i], &requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    try { allocation.memoryTypeIndex = findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return false; }
    if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &hdrImageMemories_[i]), "vkAllocateMemory(HDR)")) return false;
    if (!checkVk(vkBindImageMemory(device_, hdrImages_[i], hdrImageMemories_[i], 0), "vkBindImageMemory(HDR)")) return false;
    if (!createImageView(hdrImages_[i], hdrFormat_, VK_IMAGE_ASPECT_COLOR_BIT, hdrImageViews_[i])) return false;
  }
  const auto createGBufferTargets = [this, count](
      std::vector<VkImage>& images, std::vector<VkDeviceMemory>& memories,
      std::vector<VkImageView>& views, const char* label) -> bool {
    images.assign(count, VK_NULL_HANDLE);
    memories.assign(count, VK_NULL_HANDLE);
    views.assign(count, VK_NULL_HANDLE);
    for (std::size_t i = 0; i < count; ++i) {
      VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
      imageInfo.imageType = VK_IMAGE_TYPE_2D;
      imageInfo.extent = {swapchainExtent_.width, swapchainExtent_.height, 1};
      imageInfo.mipLevels = 1;
      imageInfo.arrayLayers = 1;
      imageInfo.format = hdrFormat_;
      imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
      imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
      imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
      imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
      if (!checkVk(vkCreateImage(device_, &imageInfo, nullptr, &images[i]), label)) return false;

      VkMemoryRequirements requirements{};
      vkGetImageMemoryRequirements(device_, images[i], &requirements);
      VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
      allocation.allocationSize = requirements.size;
      try {
        allocation.memoryTypeIndex = findMemoryType(
          requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
      } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return false;
      }
      if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &memories[i]), label) ||
          !checkVk(vkBindImageMemory(device_, images[i], memories[i], 0), label) ||
          !createImageView(images[i], hdrFormat_, VK_IMAGE_ASPECT_COLOR_BIT, views[i])) {
        return false;
      }
    }
    return true;
  };
  if (!createGBufferTargets(gbufferNormalImages_, gbufferNormalMemories_,
                            gbufferNormalViews_, "create normal/roughness G-buffer") ||
      !createGBufferTargets(gbufferAlbedoImages_, gbufferAlbedoMemories_,
                            gbufferAlbedoViews_, "create albedo/metallic G-buffer")) return false;

  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sampler.magFilter = VK_FILTER_LINEAR; sampler.minFilter = VK_FILTER_LINEAR;
  sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.maxAnisotropy = 1.0F; sampler.minLod = 0.0F; sampler.maxLod = 0.0F;
  return checkVk(vkCreateSampler(device_, &sampler, nullptr, &hdrSampler_), "vkCreateSampler(HDR)");
}


bool VulkanContext::createScreenSpaceRenderPass() {
  VkAttachmentDescription color{};
  color.format = hdrFormat_;
  color.samples = VK_SAMPLE_COUNT_1_BIT;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  color.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

  VkAttachmentReference colorReference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &colorReference;

  std::array<VkSubpassDependency, 2> dependencies{};
  dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[0].dstSubpass = 0;
  dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
  dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  dependencies[1].srcSubpass = 0;
  dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

  VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  info.attachmentCount = 1;
  info.pAttachments = &color;
  info.subpassCount = 1;
  info.pSubpasses = &subpass;
  info.dependencyCount = static_cast<std::uint32_t>(dependencies.size());
  info.pDependencies = dependencies.data();
  return checkVk(vkCreateRenderPass(device_, &info, nullptr, &screenSpaceRenderPass_),
                 "vkCreateRenderPass(screen-space effects)");
}

bool VulkanContext::createScreenSpacePipeline(const std::filesystem::path& fragmentPath,
                                               VkPipeline& pipeline) {
  std::vector<std::uint32_t> vertexCode, fragmentCode;
  const auto shaderDirectory = executableDirectory() / L"shaders";
  if (!loadShader(shaderDirectory / L"sky.vert.spv", vertexCode) ||
      !loadShader(fragmentPath, fragmentCode)) return false;

  const VkShaderModule vertexModule = createShaderModule(device_, vertexCode);
  const VkShaderModule fragmentModule = createShaderModule(device_, fragmentCode);
  if (vertexModule == VK_NULL_HANDLE || fragmentModule == VK_NULL_HANDLE) {
    if (vertexModule != VK_NULL_HANDLE) vkDestroyShaderModule(device_, vertexModule, nullptr);
    if (fragmentModule != VK_NULL_HANDLE) vkDestroyShaderModule(device_, fragmentModule, nullptr);
    return false;
  }

  VkPipelineShaderStageCreateInfo vertexStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vertexStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
  vertexStage.module = vertexModule;
  vertexStage.pName = "main";
  VkPipelineShaderStageCreateInfo fragmentStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fragmentStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  fragmentStage.module = fragmentModule;
  fragmentStage.pName = "main";
  const std::array stages{vertexStage, fragmentStage};

  VkPipelineVertexInputStateCreateInfo vertexInput{
    VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo assembly{
    VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo viewport{
    VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport.viewportCount = 1;
  viewport.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster{
    VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1.0F;
  VkPipelineMultisampleStateCreateInfo multisampling{
    VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo depth{
    VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth.depthTestEnable = VK_FALSE;
  depth.depthWriteEnable = VK_FALSE;

  VkPipelineColorBlendAttachmentState attachment{};
  attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                              VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo blending{
    VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blending.attachmentCount = 1;
  blending.pAttachments = &attachment;

  const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
  dynamic.pDynamicStates = dynamicStates.data();

  VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  info.stageCount = static_cast<std::uint32_t>(stages.size());
  info.pStages = stages.data();
  info.pVertexInputState = &vertexInput;
  info.pInputAssemblyState = &assembly;
  info.pViewportState = &viewport;
  info.pRasterizationState = &raster;
  info.pMultisampleState = &multisampling;
  info.pDepthStencilState = &depth;
  info.pColorBlendState = &blending;
  info.pDynamicState = &dynamic;
  info.layout = screenSpacePipelineLayout_;
  info.renderPass = screenSpaceRenderPass_;
  info.subpass = 0;
  const bool success = checkVk(vkCreateGraphicsPipelines(
    device_, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline),
    "vkCreateGraphicsPipelines(screen-space)");

  vkDestroyShaderModule(device_, fragmentModule, nullptr);
  vkDestroyShaderModule(device_, vertexModule, nullptr);
  return success;
}


bool VulkanContext::createDepthPyramidPipeline() {
  std::vector<std::uint32_t> vertexCode, fragmentCode;
  const auto shaderDirectory = executableDirectory() / L"shaders";
  if (!loadShader(shaderDirectory / L"sky.vert.spv", vertexCode) ||
      !loadShader(shaderDirectory / L"depth_pyramid.frag.spv", fragmentCode)) return false;

  const VkShaderModule vertexModule = createShaderModule(device_, vertexCode);
  const VkShaderModule fragmentModule = createShaderModule(device_, fragmentCode);
  if (vertexModule == VK_NULL_HANDLE || fragmentModule == VK_NULL_HANDLE) {
    if (vertexModule != VK_NULL_HANDLE) vkDestroyShaderModule(device_, vertexModule, nullptr);
    if (fragmentModule != VK_NULL_HANDLE) vkDestroyShaderModule(device_, fragmentModule, nullptr);
    return false;
  }

  VkPipelineShaderStageCreateInfo vertexStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vertexStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
  vertexStage.module = vertexModule;
  vertexStage.pName = "main";
  VkPipelineShaderStageCreateInfo fragmentStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fragmentStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  fragmentStage.module = fragmentModule;
  fragmentStage.pName = "main";
  const std::array stages{vertexStage, fragmentStage};

  VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport.viewportCount = 1;
  viewport.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1.0F;
  VkPipelineMultisampleStateCreateInfo multisampling{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth.depthTestEnable = VK_FALSE;
  depth.depthWriteEnable = VK_FALSE;

  VkPipelineColorBlendAttachmentState attachment{};
  attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                              VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blending.attachmentCount = 1;
  blending.pAttachments = &attachment;

  const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
  dynamic.pDynamicStates = dynamicStates.data();

  VkPushConstantRange pushRange{};
  pushRange.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  pushRange.size = sizeof(std::int32_t);
  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.setLayoutCount = 1;
  layout.pSetLayouts = &depthPyramidDescriptorSetLayout_;
  layout.pushConstantRangeCount = 1;
  layout.pPushConstantRanges = &pushRange;

  bool ok = checkVk(vkCreatePipelineLayout(
    device_, &layout, nullptr, &depthPyramidPipelineLayout_),
    "vkCreatePipelineLayout(depth hierarchy)");
  if (ok) {
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = static_cast<std::uint32_t>(stages.size());
    info.pStages = stages.data();
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisampling;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blending;
    info.pDynamicState = &dynamic;
    info.layout = depthPyramidPipelineLayout_;
    info.renderPass = screenSpaceRenderPass_;
    info.subpass = 0;
    ok = checkVk(vkCreateGraphicsPipelines(
      device_, VK_NULL_HANDLE, 1, &info, nullptr, &depthPyramidPipeline_),
      "vkCreateGraphicsPipelines(depth hierarchy)");
  }

  vkDestroyShaderModule(device_, fragmentModule, nullptr);
  vkDestroyShaderModule(device_, vertexModule, nullptr);
  return ok;
}

bool VulkanContext::createDepthPyramidResources() {
  if (screenSpaceExtent_.width == 0U || screenSpaceExtent_.height == 0U ||
      depthImageViews_.size() != swapchainImages_.size() ||
      screenSpaceRenderPass_ == VK_NULL_HANDLE) return false;

  depthPyramidMipLevels_ = 1U;
  for (std::uint32_t dimension = std::max(screenSpaceExtent_.width, screenSpaceExtent_.height);
       dimension > 1U; dimension >>= 1U) {
    ++depthPyramidMipLevels_;
  }

  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sampler.magFilter = VK_FILTER_NEAREST;
  sampler.minFilter = VK_FILTER_NEAREST;
  sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.maxAnisotropy = 1.0F;
  sampler.minLod = 0.0F;
  sampler.maxLod = static_cast<float>(depthPyramidMipLevels_ - 1U);
  if (!checkVk(vkCreateSampler(device_, &sampler, nullptr, &depthPyramidSampler_),
               "vkCreateSampler(depth hierarchy)")) return false;

  const std::size_t imageCount = swapchainImages_.size();
  const std::size_t descriptorCount = imageCount * depthPyramidMipLevels_;
  depthPyramids_.resize(imageCount);

  VkDescriptorSetLayoutBinding binding{};
  binding.binding = 0;
  binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  binding.descriptorCount = 1;
  binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  VkDescriptorSetLayoutCreateInfo descriptorLayout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  descriptorLayout.bindingCount = 1;
  descriptorLayout.pBindings = &binding;
  if (!checkVk(vkCreateDescriptorSetLayout(
      device_, &descriptorLayout, nullptr, &depthPyramidDescriptorSetLayout_),
      "vkCreateDescriptorSetLayout(depth hierarchy)")) return false;

  VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                static_cast<std::uint32_t>(descriptorCount)};
  VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pool.maxSets = static_cast<std::uint32_t>(descriptorCount);
  pool.poolSizeCount = 1;
  pool.pPoolSizes = &poolSize;
  if (!checkVk(vkCreateDescriptorPool(
      device_, &pool, nullptr, &depthPyramidDescriptorPool_),
      "vkCreateDescriptorPool(depth hierarchy)")) return false;

  std::vector<VkDescriptorSetLayout> layouts(descriptorCount, depthPyramidDescriptorSetLayout_);
  std::vector<VkDescriptorSet> descriptors(descriptorCount, VK_NULL_HANDLE);
  VkDescriptorSetAllocateInfo descriptorAllocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  descriptorAllocation.descriptorPool = depthPyramidDescriptorPool_;
  descriptorAllocation.descriptorSetCount = static_cast<std::uint32_t>(descriptorCount);
  descriptorAllocation.pSetLayouts = layouts.data();
  if (!checkVk(vkAllocateDescriptorSets(
      device_, &descriptorAllocation, descriptors.data()),
      "vkAllocateDescriptorSets(depth hierarchy)")) return false;

  for (std::size_t imageIndex = 0; imageIndex < imageCount; ++imageIndex) {
    auto& pyramid = depthPyramids_[imageIndex];
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType = VK_IMAGE_TYPE_2D;
    image.extent = {screenSpaceExtent_.width, screenSpaceExtent_.height, 1};
    image.mipLevels = depthPyramidMipLevels_;
    image.arrayLayers = 1;
    image.format = hdrFormat_;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (!checkVk(vkCreateImage(device_, &image, nullptr, &pyramid.image),
                 "vkCreateImage(depth hierarchy)")) return false;

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, pyramid.image, &requirements);
    VkMemoryAllocateInfo memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    memory.allocationSize = requirements.size;
    try {
      memory.memoryTypeIndex = findMemoryType(
        requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    } catch (const std::exception& error) {
      std::cerr << error.what() << '\n';
      return false;
    }
    if (!checkVk(vkAllocateMemory(device_, &memory, nullptr, &pyramid.memory),
                 "vkAllocateMemory(depth hierarchy)") ||
        !checkVk(vkBindImageMemory(device_, pyramid.image, pyramid.memory, 0),
                 "vkBindImageMemory(depth hierarchy)")) return false;

    VkImageViewCreateInfo fullView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    fullView.image = pyramid.image;
    fullView.viewType = VK_IMAGE_VIEW_TYPE_2D;
    fullView.format = hdrFormat_;
    fullView.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, depthPyramidMipLevels_, 0, 1};
    if (!checkVk(vkCreateImageView(device_, &fullView, nullptr, &pyramid.fullView),
                 "vkCreateImageView(depth hierarchy full)")) return false;

    pyramid.mipViews.resize(depthPyramidMipLevels_, VK_NULL_HANDLE);
    pyramid.mipFramebuffers.resize(depthPyramidMipLevels_, VK_NULL_HANDLE);
    pyramid.buildDescriptorSets.resize(depthPyramidMipLevels_, VK_NULL_HANDLE);
    for (std::uint32_t mip = 0; mip < depthPyramidMipLevels_; ++mip) {
      VkImageViewCreateInfo mipView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
      mipView.image = pyramid.image;
      mipView.viewType = VK_IMAGE_VIEW_TYPE_2D;
      mipView.format = hdrFormat_;
      mipView.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, 1};
      if (!checkVk(vkCreateImageView(
          device_, &mipView, nullptr, &pyramid.mipViews[mip]),
          "vkCreateImageView(depth hierarchy mip)")) return false;

      VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
      framebuffer.renderPass = screenSpaceRenderPass_;
      framebuffer.attachmentCount = 1;
      framebuffer.pAttachments = &pyramid.mipViews[mip];
      framebuffer.width = std::max(1U, screenSpaceExtent_.width >> mip);
      framebuffer.height = std::max(1U, screenSpaceExtent_.height >> mip);
      framebuffer.layers = 1;
      if (!checkVk(vkCreateFramebuffer(
          device_, &framebuffer, nullptr, &pyramid.mipFramebuffers[mip]),
          "vkCreateFramebuffer(depth hierarchy mip)")) return false;

      const std::size_t descriptorIndex = imageIndex * depthPyramidMipLevels_ + mip;
      pyramid.buildDescriptorSets[mip] = descriptors[descriptorIndex];
      const VkDescriptorImageInfo source = mip == 0U
        ? VkDescriptorImageInfo{depthSampler_, depthImageViews_[imageIndex],
                                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}
        : VkDescriptorImageInfo{depthPyramidSampler_, pyramid.mipViews[mip - 1U],
                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
      write.dstSet = pyramid.buildDescriptorSets[mip];
      write.dstBinding = 0;
      write.descriptorCount = 1;
      write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      write.pImageInfo = &source;
      vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }
  }
  return createDepthPyramidPipeline();
}

void VulkanContext::cleanupDepthPyramidResources() {
  if (depthPyramidPipeline_ != VK_NULL_HANDLE) {
    vkDestroyPipeline(device_, depthPyramidPipeline_, nullptr);
    depthPyramidPipeline_ = VK_NULL_HANDLE;
  }
  if (depthPyramidPipelineLayout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(device_, depthPyramidPipelineLayout_, nullptr);
    depthPyramidPipelineLayout_ = VK_NULL_HANDLE;
  }
  if (depthPyramidDescriptorPool_ != VK_NULL_HANDLE) {
    vkDestroyDescriptorPool(device_, depthPyramidDescriptorPool_, nullptr);
    depthPyramidDescriptorPool_ = VK_NULL_HANDLE;
  }
  if (depthPyramidDescriptorSetLayout_ != VK_NULL_HANDLE) {
    vkDestroyDescriptorSetLayout(device_, depthPyramidDescriptorSetLayout_, nullptr);
    depthPyramidDescriptorSetLayout_ = VK_NULL_HANDLE;
  }
  for (auto& pyramid : depthPyramids_) {
    for (const auto framebuffer : pyramid.mipFramebuffers)
      if (framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, framebuffer, nullptr);
    for (const auto view : pyramid.mipViews)
      if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
    if (pyramid.fullView != VK_NULL_HANDLE) vkDestroyImageView(device_, pyramid.fullView, nullptr);
    if (pyramid.image != VK_NULL_HANDLE) vkDestroyImage(device_, pyramid.image, nullptr);
    if (pyramid.memory != VK_NULL_HANDLE) vkFreeMemory(device_, pyramid.memory, nullptr);
    pyramid = {};
  }
  depthPyramids_.clear();
  if (depthPyramidSampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(device_, depthPyramidSampler_, nullptr);
    depthPyramidSampler_ = VK_NULL_HANDLE;
  }
  depthPyramidMipLevels_ = 0U;
}

bool VulkanContext::createScreenSpaceResources() {
  if (!createScreenSpaceRenderPass()) return false;

  screenSpaceExtent_ = {
    std::max(1U, swapchainExtent_.width / 2U),
    std::max(1U, swapchainExtent_.height / 2U)
  };

  VkSamplerCreateInfo linearSampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  linearSampler.magFilter = VK_FILTER_LINEAR;
  linearSampler.minFilter = VK_FILTER_LINEAR;
  linearSampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  linearSampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  linearSampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  linearSampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  linearSampler.maxAnisotropy = 1.0F;
  linearSampler.minLod = 0.0F;
  linearSampler.maxLod = 0.0F;
  if (!checkVk(vkCreateSampler(device_, &linearSampler, nullptr, &screenSpaceSampler_),
               "vkCreateSampler(screen-space linear)")) return false;

  VkSamplerCreateInfo pointSampler = linearSampler;
  pointSampler.magFilter = VK_FILTER_NEAREST;
  pointSampler.minFilter = VK_FILTER_NEAREST;
  pointSampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  if (!checkVk(vkCreateSampler(device_, &pointSampler, nullptr, &depthSampler_),
               "vkCreateSampler(screen-space depth)")) return false;

  const std::size_t count = swapchainImages_.size();
  ssrTargets_.resize(count);
  ssgiTargets_.resize(count);
  screenSpaceFrames_.resize(count);

  const auto createTarget = [this](ScreenSpaceImageTarget& target, const char* label) -> bool {
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType = VK_IMAGE_TYPE_2D;
    image.extent = {screenSpaceExtent_.width, screenSpaceExtent_.height, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.format = hdrFormat_;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (!checkVk(vkCreateImage(device_, &image, nullptr, &target.image), label)) return false;

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, target.image, &requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    try {
      allocation.memoryTypeIndex = findMemoryType(
        requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    } catch (const std::exception& error) {
      std::cerr << error.what() << '\n';
      return false;
    }
    if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &target.memory), label) ||
        !checkVk(vkBindImageMemory(device_, target.image, target.memory, 0), label) ||
        !createImageView(target.image, hdrFormat_, VK_IMAGE_ASPECT_COLOR_BIT, target.view)) {
      return false;
    }

    VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    framebuffer.renderPass = screenSpaceRenderPass_;
    framebuffer.attachmentCount = 1;
    framebuffer.pAttachments = &target.view;
    framebuffer.width = screenSpaceExtent_.width;
    framebuffer.height = screenSpaceExtent_.height;
    framebuffer.layers = 1;
    return checkVk(vkCreateFramebuffer(device_, &framebuffer, nullptr, &target.framebuffer), label);
  };

  for (std::size_t i = 0; i < count; ++i) {
    if (!createTarget(ssrTargets_[i], "create SSR half-resolution target") ||
        !createTarget(ssgiTargets_[i], "create SSGI half-resolution target")) return false;
    auto& frame = screenSpaceFrames_[i];
    if (!createBuffer(sizeof(ScreenSpaceUniformData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        frame.uniformBuffer, frame.uniformMemory)) return false;
  }

  std::array<VkDescriptorSetLayoutBinding, 11> bindings{};
  bindings[0].binding = 0;
  bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  bindings[0].descriptorCount = 1;
  bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  for (std::uint32_t binding = 1; binding < static_cast<std::uint32_t>(bindings.size()); ++binding) {
    bindings[binding].binding = binding;
    bindings[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[binding].descriptorCount = 1;
    bindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  }
  VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  layout.bindingCount = static_cast<std::uint32_t>(bindings.size());
  layout.pBindings = bindings.data();
  if (!checkVk(vkCreateDescriptorSetLayout(
      device_, &layout, nullptr, &screenSpaceDescriptorSetLayout_),
      "vkCreateDescriptorSetLayout(screen-space)")) return false;

  const std::array<VkDescriptorPoolSize, 2> poolSizes{{
    {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, static_cast<std::uint32_t>(count)},
    {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, static_cast<std::uint32_t>(count * 10U)}
  }};
  VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pool.maxSets = static_cast<std::uint32_t>(count);
  pool.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
  pool.pPoolSizes = poolSizes.data();
  if (!checkVk(vkCreateDescriptorPool(
      device_, &pool, nullptr, &screenSpaceDescriptorPool_),
      "vkCreateDescriptorPool(screen-space)")) return false;

  std::vector<VkDescriptorSetLayout> layouts(count, screenSpaceDescriptorSetLayout_);
  std::vector<VkDescriptorSet> descriptorSets(count, VK_NULL_HANDLE);
  VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  allocation.descriptorPool = screenSpaceDescriptorPool_;
  allocation.descriptorSetCount = static_cast<std::uint32_t>(count);
  allocation.pSetLayouts = layouts.data();
  if (!checkVk(vkAllocateDescriptorSets(
      device_, &allocation, descriptorSets.data()),
      "vkAllocateDescriptorSets(screen-space)")) return false;

  for (std::size_t i = 0; i < count; ++i) {
    screenSpaceFrames_[i].descriptorSet = descriptorSets[i];
  }

  VkPipelineLayoutCreateInfo pipelineLayout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pipelineLayout.setLayoutCount = 1;
  pipelineLayout.pSetLayouts = &screenSpaceDescriptorSetLayout_;
  if (!checkVk(vkCreatePipelineLayout(
      device_, &pipelineLayout, nullptr, &screenSpacePipelineLayout_),
      "vkCreatePipelineLayout(screen-space)")) return false;

  if (!createScreenSpacePipeline(executableDirectory() / L"shaders" / L"ssr.frag.spv",
                                 ssrPipeline_) ||
      !createScreenSpacePipeline(executableDirectory() / L"shaders" / L"ssgi.frag.spv",
                                 ssgiPipeline_) ||
      !createDepthPyramidResources()) return false;

  for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(count); ++i) {
    // Initial descriptors are valid immediately; they are refreshed again before
    // each frame so a newly imported HDR environment is always observed.
    if (!updateScreenSpaceResources(i, glm::vec4(0.0F, 0.0F,
        static_cast<float>(swapchainExtent_.width), static_cast<float>(swapchainExtent_.height)),
        screenSpaceSettings_)) return false;
  }
  return true;
}

bool VulkanContext::updateScreenSpaceResources(std::uint32_t imageIndex,
                                                const glm::vec4& viewportRect,
                                                const render::ScreenSpaceSettings& settings) {
  if (imageIndex >= screenSpaceFrames_.size() ||
      imageIndex >= hdrImageViews_.size() || imageIndex >= depthImageViews_.size() ||
      imageIndex >= gbufferNormalViews_.size() || imageIndex >= gbufferAlbedoViews_.size() ||
      depthPyramids_.empty() || ssgiTargets_.empty()) return false;

  const auto safeSettings = render::sanitizeScreenSpaceSettings(settings);
  const float width = static_cast<float>(swapchainExtent_.width);
  const float height = static_cast<float>(swapchainExtent_.height);
  const float aspect = width / std::max(height, 1.0F);
  ScreenSpaceUniformData data;
  const float viewportAspect = viewportRect.z > 1.0F && viewportRect.w > 1.0F
    ? viewportRect.z / viewportRect.w : aspect;
  const glm::mat4 screenViewProjection = camera_.viewProjection(viewportAspect);
  data.inverseViewProjection = glm::inverse(screenViewProjection);
  data.viewProjection = screenViewProjection;
  data.cameraPosition = glm::vec4(camera_.position(), 1.0F);
  data.viewportUvTransform = {
    std::clamp(viewportRect.x / std::max(width, 1.0F), 0.0F, 1.0F),
    std::clamp(viewportRect.y / std::max(height, 1.0F), 0.0F, 1.0F),
    std::clamp(viewportRect.z / std::max(width, 1.0F), 0.0F, 1.0F),
    std::clamp(viewportRect.w / std::max(height, 1.0F), 0.0F, 1.0F)
  };
  data.screenInfo = {width, height, 1.0F / std::max(width, 1.0F),
                     1.0F / std::max(height, 1.0F)};
  data.traceParameters = {
    safeSettings.reflectionsEnabled && safeSettings.reflectionStrength > 0.0F
      ? safeSettings.reflectionMaxDistance : 0.0F,
    safeSettings.reflectionThickness,
    safeSettings.indirectRadiusPixels,
    safeSettings.indirectLightingEnabled && safeSettings.indirectStrength > 0.0F
      ? 1.0F : 0.0F
  };

  const bool historyCanBeUsed = hasSsgiHistory_ &&
    safeSettings.indirectLightingEnabled &&
    previousSsgiHistoryImageIndex_ < ssgiTargets_.size() &&
    previousSsgiHistoryImageIndex_ != imageIndex;
  const std::uint32_t historyIndex = historyCanBeUsed
    ? previousSsgiHistoryImageIndex_
    : static_cast<std::uint32_t>((imageIndex + 1U) % ssgiTargets_.size());
  data.previousViewProjection = historyCanBeUsed
    ? previousViewProjection_ : screenViewProjection;
  data.temporalSettings = {
    historyCanBeUsed ? 1.0F : 0.0F,
    safeSettings.indirectHistoryWeight,
    0.003F,
    0.82F
  };
  data.previousViewportUvTransform = historyCanBeUsed
    ? previousViewportUvTransform_ : data.viewportUvTransform;
  data.frameInfo = {static_cast<float>(screenSpaceFrameIndex_ % 4096U), width, height, 0.0F};

  auto& frame = screenSpaceFrames_[imageIndex];
  void* mapped = nullptr;
  if (!checkVk(vkMapMemory(device_, frame.uniformMemory, 0,
                           sizeof(ScreenSpaceUniformData), 0, &mapped),
               "vkMapMemory(screen-space uniforms)")) return false;
  std::memcpy(mapped, &data, sizeof(data));
  vkUnmapMemory(device_, frame.uniformMemory);

  VkDescriptorBufferInfo bufferInfo{};
  bufferInfo.buffer = frame.uniformBuffer;
  bufferInfo.offset = 0;
  bufferInfo.range = sizeof(ScreenSpaceUniformData);

  if (imageIndex >= depthPyramids_.size() ||
      depthPyramids_[imageIndex].fullView == VK_NULL_HANDLE) return false;
  const std::array<VkDescriptorImageInfo, 10> images{{
    {hdrSampler_, hdrImageViews_[imageIndex], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    {depthSampler_, depthImageViews_[imageIndex], VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
    {screenSpaceSampler_, gbufferNormalViews_[imageIndex], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    {screenSpaceSampler_, gbufferAlbedoViews_[imageIndex], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    {prefilteredEnvironmentMap_.sampler, prefilteredEnvironmentMap_.view,
     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    {brdfIntegrationLut_.sampler, brdfIntegrationLut_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    {depthPyramidSampler_, depthPyramids_[imageIndex].fullView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    {screenSpaceSampler_, ssgiTargets_[historyIndex].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    {depthSampler_, depthImageViews_[historyIndex], VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
    {depthSampler_, gbufferNormalViews_[historyIndex], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
  }};
  std::array<VkWriteDescriptorSet, 11> writes{};
  writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  writes[0].dstSet = frame.descriptorSet;
  writes[0].dstBinding = 0;
  writes[0].descriptorCount = 1;
  writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  writes[0].pBufferInfo = &bufferInfo;
  for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(images.size()); ++i) {
    writes[i + 1U].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i + 1U].dstSet = frame.descriptorSet;
    writes[i + 1U].dstBinding = i + 1U;
    writes[i + 1U].descriptorCount = 1;
    writes[i + 1U].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[i + 1U].pImageInfo = &images[i];
  }
  vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()),
                         writes.data(), 0, nullptr);
  return true;
}

void VulkanContext::cleanupScreenSpaceResources() {
  if (ssrPipeline_ != VK_NULL_HANDLE) {
    vkDestroyPipeline(device_, ssrPipeline_, nullptr);
    ssrPipeline_ = VK_NULL_HANDLE;
  }
  if (ssgiPipeline_ != VK_NULL_HANDLE) {
    vkDestroyPipeline(device_, ssgiPipeline_, nullptr);
    ssgiPipeline_ = VK_NULL_HANDLE;
  }
  if (screenSpacePipelineLayout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(device_, screenSpacePipelineLayout_, nullptr);
    screenSpacePipelineLayout_ = VK_NULL_HANDLE;
  }

  // Free descriptor sets before the images, samplers and UBOs they reference.
  if (screenSpaceDescriptorPool_ != VK_NULL_HANDLE) {
    vkDestroyDescriptorPool(device_, screenSpaceDescriptorPool_, nullptr);
    screenSpaceDescriptorPool_ = VK_NULL_HANDLE;
  }
  if (screenSpaceDescriptorSetLayout_ != VK_NULL_HANDLE) {
    vkDestroyDescriptorSetLayout(device_, screenSpaceDescriptorSetLayout_, nullptr);
    screenSpaceDescriptorSetLayout_ = VK_NULL_HANDLE;
  }

  const auto destroyTargets = [this](std::vector<ScreenSpaceImageTarget>& targets) {
    for (auto& target : targets) {
      if (target.framebuffer != VK_NULL_HANDLE)
        vkDestroyFramebuffer(device_, target.framebuffer, nullptr);
      if (target.view != VK_NULL_HANDLE)
        vkDestroyImageView(device_, target.view, nullptr);
      if (target.image != VK_NULL_HANDLE)
        vkDestroyImage(device_, target.image, nullptr);
      if (target.memory != VK_NULL_HANDLE)
        vkFreeMemory(device_, target.memory, nullptr);
      target = {};
    }
    targets.clear();
  };
  destroyTargets(ssrTargets_);
  destroyTargets(ssgiTargets_);

  for (auto& frame : screenSpaceFrames_) {
    if (frame.uniformBuffer != VK_NULL_HANDLE)
      vkDestroyBuffer(device_, frame.uniformBuffer, nullptr);
    if (frame.uniformMemory != VK_NULL_HANDLE)
      vkFreeMemory(device_, frame.uniformMemory, nullptr);
    frame = {};
  }
  screenSpaceFrames_.clear();
  hasSsgiHistory_ = false;
  previousSsgiHistoryImageIndex_ = 0U;
  previousViewProjection_ = glm::mat4(1.0F);
  previousViewportUvTransform_ = glm::vec4(0.0F, 0.0F, 1.0F, 1.0F);

  // Destroy Hi-Z descriptors before their source depth sampler and before the
  // shared render pass that owns their per-mip framebuffers.
  cleanupDepthPyramidResources();
  if (screenSpaceSampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(device_, screenSpaceSampler_, nullptr);
    screenSpaceSampler_ = VK_NULL_HANDLE;
  }
  if (depthSampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(device_, depthSampler_, nullptr);
    depthSampler_ = VK_NULL_HANDLE;
  }
  if (screenSpaceRenderPass_ != VK_NULL_HANDLE) {
    vkDestroyRenderPass(device_, screenSpaceRenderPass_, nullptr);
    screenSpaceRenderPass_ = VK_NULL_HANDLE;
  }
  screenSpaceExtent_ = {};
}

bool VulkanContext::createToneMappingResources() {
  if (hdrImageViews_.size() != ssrTargets_.size() ||
      hdrImageViews_.size() != ssgiTargets_.size() ||
      hdrImageViews_.empty()) return false;

  std::array<VkDescriptorSetLayoutBinding, 5> bindings{};
  for (std::uint32_t binding = 0; binding < static_cast<std::uint32_t>(bindings.size()); ++binding) {
    bindings[binding].binding = binding;
    bindings[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[binding].descriptorCount = 1;
    bindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  }
  VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  layout.bindingCount = static_cast<std::uint32_t>(bindings.size());
  layout.pBindings = bindings.data();
  if (!checkVk(vkCreateDescriptorSetLayout(
      device_, &layout, nullptr, &toneMapDescriptorSetLayout_),
      "vkCreateDescriptorSetLayout(tone mapping)")) return false;

  VkDescriptorPoolSize size{
    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
    static_cast<std::uint32_t>(hdrImageViews_.size() * bindings.size())
  };
  VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pool.maxSets = static_cast<std::uint32_t>(hdrImageViews_.size());
  pool.poolSizeCount = 1;
  pool.pPoolSizes = &size;
  if (!checkVk(vkCreateDescriptorPool(
      device_, &pool, nullptr, &toneMapDescriptorPool_),
      "vkCreateDescriptorPool(tone mapping)")) return false;

  std::vector<VkDescriptorSetLayout> layouts(hdrImageViews_.size(), toneMapDescriptorSetLayout_);
  toneMapDescriptorSets_.resize(hdrImageViews_.size(), VK_NULL_HANDLE);
  VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  allocation.descriptorPool = toneMapDescriptorPool_;
  allocation.descriptorSetCount = static_cast<std::uint32_t>(layouts.size());
  allocation.pSetLayouts = layouts.data();
  if (!checkVk(vkAllocateDescriptorSets(
      device_, &allocation, toneMapDescriptorSets_.data()),
      "vkAllocateDescriptorSets(tone mapping)")) return false;

  for (std::size_t i = 0; i < toneMapDescriptorSets_.size(); ++i) {
    const std::array<VkDescriptorImageInfo, 5> images{{
      {hdrSampler_, hdrImageViews_[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {screenSpaceSampler_, ssrTargets_[i].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {screenSpaceSampler_, ssgiTargets_[i].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      {depthSampler_, depthImageViews_[i], VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
      {depthSampler_, gbufferNormalViews_[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
    }};
    std::array<VkWriteDescriptorSet, 5> writes{};
    for (std::uint32_t binding = 0; binding < static_cast<std::uint32_t>(writes.size()); ++binding) {
      writes[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[binding].dstSet = toneMapDescriptorSets_[i];
      writes[binding].dstBinding = binding;
      writes[binding].descriptorCount = 1;
      writes[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[binding].pImageInfo = &images[binding];
    }
    vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()),
                           writes.data(), 0, nullptr);
  }
  return true;
}

bool VulkanContext::createToneMappingPipeline() {
  std::vector<std::uint32_t> vertexCode, fragmentCode;
  const auto dir = executableDirectory() / L"shaders";
  if (!loadShader(dir / L"tonemap.vert.spv", vertexCode) || !loadShader(dir / L"tonemap.frag.spv", fragmentCode)) return false;
  const VkShaderModule vertex = createShaderModule(device_, vertexCode);
  const VkShaderModule fragment = createShaderModule(device_, fragmentCode);
  if (vertex == VK_NULL_HANDLE || fragment == VK_NULL_HANDLE) {
    if (vertex != VK_NULL_HANDLE) vkDestroyShaderModule(device_, vertex, nullptr);
    if (fragment != VK_NULL_HANDLE) vkDestroyShaderModule(device_, fragment, nullptr);
    return false;
  }
  VkPipelineShaderStageCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vs.stage = VK_SHADER_STAGE_VERTEX_BIT; vs.module = vertex; vs.pName = "main";
  VkPipelineShaderStageCreateInfo fs{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fs.stage = VK_SHADER_STAGE_FRAGMENT_BIT; fs.module = fragment; fs.pName = "main";
  const std::array stages{vs, fs};
  VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport.viewportCount = 1; viewport.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL; raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; raster.lineWidth = 1.0F;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth.depthTestEnable = VK_FALSE; depth.depthWriteEnable = VK_FALSE;
  VkPipelineColorBlendAttachmentState attachment{};
  attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blend.attachmentCount = 1; blend.pAttachments = &attachment;
  const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size()); dynamic.pDynamicStates = dynamicStates.data();
  VkPushConstantRange push{}; push.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT; push.size = sizeof(ToneMapPushConstants);
  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.setLayoutCount = 1; layout.pSetLayouts = &toneMapDescriptorSetLayout_;
  layout.pushConstantRangeCount = 1; layout.pPushConstantRanges = &push;
  bool ok = checkVk(vkCreatePipelineLayout(device_, &layout, nullptr, &toneMapPipelineLayout_), "vkCreatePipelineLayout(ACES)");
  if (ok) {
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = static_cast<std::uint32_t>(stages.size()); info.pStages = stages.data();
    info.pVertexInputState = &vertexInput; info.pInputAssemblyState = &assembly; info.pViewportState = &viewport;
    info.pRasterizationState = &raster; info.pMultisampleState = &ms; info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend; info.pDynamicState = &dynamic; info.layout = toneMapPipelineLayout_;
    info.renderPass = renderPass_; info.subpass = 0;
    ok = checkVk(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &toneMapPipeline_),
                 "vkCreateGraphicsPipelines(ACES)");
  }
  vkDestroyShaderModule(device_, fragment, nullptr); vkDestroyShaderModule(device_, vertex, nullptr);
  return ok;
}

bool VulkanContext::createShadowResources() {
  if (shadowImage_ != VK_NULL_HANDLE && localSpotShadowImage_ != VK_NULL_HANDLE &&
      localPointShadowImage_ != VK_NULL_HANDLE) return true;
  VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  image.imageType = VK_IMAGE_TYPE_2D;
  image.extent = {shadowExtent_.width, shadowExtent_.height, 1};
  image.mipLevels = 1;
  image.arrayLayers = kShadowCascadeCount;
  image.format = depthFormat_;
  image.tiling = VK_IMAGE_TILING_OPTIMAL;
  image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  image.samples = VK_SAMPLE_COUNT_1_BIT;
  image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!checkVk(vkCreateImage(device_, &image, nullptr, &shadowImage_), "vkCreateImage(CSM array)")) return false;

  VkMemoryRequirements requirements{};
  vkGetImageMemoryRequirements(device_, shadowImage_, &requirements);
  VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocation.allocationSize = requirements.size;
  try {
    allocation.memoryTypeIndex = findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return false;
  }
  if (!checkVk(vkAllocateMemory(device_, &allocation, nullptr, &shadowImageMemory_), "vkAllocateMemory(CSM)")) return false;
  if (!checkVk(vkBindImageMemory(device_, shadowImage_, shadowImageMemory_, 0), "vkBindImageMemory(CSM)")) return false;

  VkImageViewCreateInfo arrayView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  arrayView.image = shadowImage_;
  arrayView.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
  arrayView.format = depthFormat_;
  arrayView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  arrayView.subresourceRange.baseMipLevel = 0;
  arrayView.subresourceRange.levelCount = 1;
  arrayView.subresourceRange.baseArrayLayer = 0;
  arrayView.subresourceRange.layerCount = kShadowCascadeCount;
  if (!checkVk(vkCreateImageView(device_, &arrayView, nullptr, &shadowImageView_),
               "vkCreateImageView(CSM array)")) return false;

  for (std::uint32_t cascade = 0; cascade < kShadowCascadeCount; ++cascade) {
    VkImageViewCreateInfo layerView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    layerView.image = shadowImage_;
    layerView.viewType = VK_IMAGE_VIEW_TYPE_2D;
    layerView.format = depthFormat_;
    layerView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    layerView.subresourceRange.baseMipLevel = 0;
    layerView.subresourceRange.levelCount = 1;
    layerView.subresourceRange.baseArrayLayer = cascade;
    layerView.subresourceRange.layerCount = 1;
    if (!checkVk(vkCreateImageView(device_, &layerView, nullptr, &shadowCascadeViews_[cascade]),
                 "vkCreateImageView(CSM layer)")) return false;
  }

  VkImageCreateInfo localImage{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  localImage.imageType = VK_IMAGE_TYPE_2D;
  localImage.extent = {localSpotShadowExtent_.width, localSpotShadowExtent_.height, 1};
  localImage.mipLevels = 1;
  localImage.arrayLayers = kMaxLocalSpotShadowCount;
  localImage.format = depthFormat_;
  localImage.tiling = VK_IMAGE_TILING_OPTIMAL;
  localImage.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  localImage.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  localImage.samples = VK_SAMPLE_COUNT_1_BIT;
  localImage.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!checkVk(vkCreateImage(device_, &localImage, nullptr, &localSpotShadowImage_),
               "vkCreateImage(local spot shadow array)")) return false;

  VkMemoryRequirements localRequirements{};
  vkGetImageMemoryRequirements(device_, localSpotShadowImage_, &localRequirements);
  VkMemoryAllocateInfo localAllocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  localAllocation.allocationSize = localRequirements.size;
  try {
    localAllocation.memoryTypeIndex = findMemoryType(
      localRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  } catch (const std::exception& error) {
    std::cerr << error.what() << std::endl;
    return false;
  }
  if (!checkVk(vkAllocateMemory(device_, &localAllocation, nullptr, &localSpotShadowImageMemory_),
               "vkAllocateMemory(local spot shadows)")) return false;
  if (!checkVk(vkBindImageMemory(device_, localSpotShadowImage_,
                                 localSpotShadowImageMemory_, 0),
               "vkBindImageMemory(local spot shadows)")) return false;

  VkImageViewCreateInfo localArrayView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  localArrayView.image = localSpotShadowImage_;
  localArrayView.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
  localArrayView.format = depthFormat_;
  localArrayView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  localArrayView.subresourceRange.baseMipLevel = 0;
  localArrayView.subresourceRange.levelCount = 1;
  localArrayView.subresourceRange.baseArrayLayer = 0;
  localArrayView.subresourceRange.layerCount = kMaxLocalSpotShadowCount;
  if (!checkVk(vkCreateImageView(device_, &localArrayView, nullptr,
                                 &localSpotShadowImageView_),
               "vkCreateImageView(local spot shadow array)")) return false;

  for (std::uint32_t slot = 0; slot < kMaxLocalSpotShadowCount; ++slot) {
    VkImageViewCreateInfo layerView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    layerView.image = localSpotShadowImage_;
    layerView.viewType = VK_IMAGE_VIEW_TYPE_2D;
    layerView.format = depthFormat_;
    layerView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    layerView.subresourceRange.baseMipLevel = 0;
    layerView.subresourceRange.levelCount = 1;
    layerView.subresourceRange.baseArrayLayer = slot;
    layerView.subresourceRange.layerCount = 1;
    if (!checkVk(vkCreateImageView(device_, &layerView, nullptr,
                                   &localSpotShadowViews_[slot]),
                 "vkCreateImageView(local spot shadow layer)")) return false;
  }

  VkImageCreateInfo pointImage{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  pointImage.imageType = VK_IMAGE_TYPE_2D;
  pointImage.extent = {localPointShadowExtent_.width, localPointShadowExtent_.height, 1};
  pointImage.mipLevels = 1;
  pointImage.arrayLayers = kMaxLocalPointShadowCount * kCubeShadowFaceCount;
  pointImage.format = depthFormat_;
  pointImage.tiling = VK_IMAGE_TILING_OPTIMAL;
  pointImage.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  pointImage.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  pointImage.samples = VK_SAMPLE_COUNT_1_BIT;
  pointImage.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (!checkVk(vkCreateImage(device_, &pointImage, nullptr, &localPointShadowImage_),
               "vkCreateImage(local point shadow array)")) return false;

  VkMemoryRequirements pointRequirements{};
  vkGetImageMemoryRequirements(device_, localPointShadowImage_, &pointRequirements);
  VkMemoryAllocateInfo pointAllocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  pointAllocation.allocationSize = pointRequirements.size;
  try {
    pointAllocation.memoryTypeIndex = findMemoryType(
      pointRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  } catch (const std::exception& error) {
    std::cerr << error.what() << std::endl;
    return false;
  }
  if (!checkVk(vkAllocateMemory(device_, &pointAllocation, nullptr,
                               &localPointShadowImageMemory_),
               "vkAllocateMemory(local point shadows)")) return false;
  if (!checkVk(vkBindImageMemory(device_, localPointShadowImage_,
                                 localPointShadowImageMemory_, 0),
               "vkBindImageMemory(local point shadows)")) return false;

  VkImageViewCreateInfo pointArrayView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  pointArrayView.image = localPointShadowImage_;
  pointArrayView.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
  pointArrayView.format = depthFormat_;
  pointArrayView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  pointArrayView.subresourceRange.baseMipLevel = 0;
  pointArrayView.subresourceRange.levelCount = 1;
  pointArrayView.subresourceRange.baseArrayLayer = 0;
  pointArrayView.subresourceRange.layerCount =
    kMaxLocalPointShadowCount * kCubeShadowFaceCount;
  if (!checkVk(vkCreateImageView(device_, &pointArrayView, nullptr,
                                 &localPointShadowImageView_),
               "vkCreateImageView(local point shadow array)")) return false;

  for (std::uint32_t layer = 0;
       layer < kMaxLocalPointShadowCount * kCubeShadowFaceCount; ++layer) {
    VkImageViewCreateInfo layerView{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    layerView.image = localPointShadowImage_;
    layerView.viewType = VK_IMAGE_VIEW_TYPE_2D;
    layerView.format = depthFormat_;
    layerView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    layerView.subresourceRange.baseMipLevel = 0;
    layerView.subresourceRange.levelCount = 1;
    layerView.subresourceRange.baseArrayLayer = layer;
    layerView.subresourceRange.layerCount = 1;
    if (!checkVk(vkCreateImageView(device_, &layerView, nullptr,
                                   &localPointShadowViews_[layer]),
                 "vkCreateImageView(local point shadow face)")) return false;
  }

  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sampler.magFilter = VK_FILTER_NEAREST;
  sampler.minFilter = VK_FILTER_NEAREST;
  sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
  sampler.minLod = 0.0F;
  sampler.maxLod = 0.0F;
  return checkVk(vkCreateSampler(device_, &sampler, nullptr, &shadowSampler_), "vkCreateSampler(CSM)");
}



bool VulkanContext::refreshShadowDescriptors() {
  if (device_ == VK_NULL_HANDLE || shadowSampler_ == VK_NULL_HANDLE ||
      shadowImageView_ == VK_NULL_HANDLE || localSpotShadowImageView_ == VK_NULL_HANDLE ||
      localPointShadowImageView_ == VK_NULL_HANDLE) return false;
  VkDescriptorImageInfo imageInfo{};
  imageInfo.sampler = shadowSampler_;
  imageInfo.imageView = shadowImageView_;
  imageInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
  VkDescriptorImageInfo localImageInfo{};
  localImageInfo.sampler = shadowSampler_;
  localImageInfo.imageView = localSpotShadowImageView_;
  localImageInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
  VkDescriptorImageInfo pointImageInfo{};
  pointImageInfo.sampler = shadowSampler_;
  pointImageInfo.imageView = localPointShadowImageView_;
  pointImageInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
  for (const auto& [entityId, resources] : drawUniformResources_) {
    (void)entityId;
    for (const auto descriptorSet : resources.descriptorSets) {
      std::array<VkWriteDescriptorSet, 3> writes{};
      writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[0].dstSet = descriptorSet;
      writes[0].dstBinding = 1;
      writes[0].descriptorCount = 1;
      writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[0].pImageInfo = &imageInfo;
      writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[1].dstSet = descriptorSet;
      writes[1].dstBinding = 11;
      writes[1].descriptorCount = 1;
      writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[1].pImageInfo = &localImageInfo;
      writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[2].dstSet = descriptorSet;
      writes[2].dstBinding = 12;
      writes[2].descriptorCount = 1;
      writes[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[2].pImageInfo = &pointImageInfo;
      vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()),
                             writes.data(), 0, nullptr);
    }
  }
  return true;
}

bool VulkanContext::createShadowRenderPass() {
  VkAttachmentDescription attachment{};
  attachment.format = depthFormat_; attachment.samples = VK_SAMPLE_COUNT_1_BIT;
  attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
  VkAttachmentReference depthRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass{}; subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.pDepthStencilAttachment = &depthRef;
  std::array<VkSubpassDependency, 2> dependencies{};
  dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL; dependencies[0].dstSubpass = 0;
  dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  dependencies[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
  dependencies[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
  dependencies[1].srcSubpass = 0; dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[1].srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  dependencies[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
  dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  info.attachmentCount = 1; info.pAttachments = &attachment; info.subpassCount = 1; info.pSubpasses = &subpass;
  info.dependencyCount = static_cast<std::uint32_t>(dependencies.size()); info.pDependencies = dependencies.data();
  return checkVk(vkCreateRenderPass(device_, &info, nullptr, &shadowRenderPass_), "vkCreateRenderPass(shadow)");
}

bool VulkanContext::createShadowFramebuffer() {
  for (std::uint32_t cascade = 0; cascade < kShadowCascadeCount; ++cascade) {
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = shadowRenderPass_;
    info.attachmentCount = 1;
    info.pAttachments = &shadowCascadeViews_[cascade];
    info.width = shadowExtent_.width;
    info.height = shadowExtent_.height;
    info.layers = 1;
    if (!checkVk(vkCreateFramebuffer(device_, &info, nullptr, &shadowFramebuffers_[cascade]),
                 "vkCreateFramebuffer(CSM layer)")) return false;
  }
  for (std::uint32_t slot = 0; slot < kMaxLocalSpotShadowCount; ++slot) {
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = shadowRenderPass_;
    info.attachmentCount = 1;
    info.pAttachments = &localSpotShadowViews_[slot];
    info.width = localSpotShadowExtent_.width;
    info.height = localSpotShadowExtent_.height;
    info.layers = 1;
    if (!checkVk(vkCreateFramebuffer(device_, &info, nullptr,
                                     &localSpotShadowFramebuffers_[slot]),
                 "vkCreateFramebuffer(local spot shadow layer)")) return false;
  }
  for (std::uint32_t layer = 0;
       layer < kMaxLocalPointShadowCount * kCubeShadowFaceCount; ++layer) {
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = shadowRenderPass_;
    info.attachmentCount = 1;
    info.pAttachments = &localPointShadowViews_[layer];
    info.width = localPointShadowExtent_.width;
    info.height = localPointShadowExtent_.height;
    info.layers = 1;
    if (!checkVk(vkCreateFramebuffer(device_, &info, nullptr,
                                     &localPointShadowFramebuffers_[layer]),
                 "vkCreateFramebuffer(local point shadow face)")) return false;
  }
  return true;
}



bool VulkanContext::createShadowPipeline() {
  std::vector<std::uint32_t> code;
  if (!loadShader(executableDirectory() / L"shaders" / L"shadow.vert.spv", code)) return false;
  const VkShaderModule module = createShaderModule(device_, code);
  if (module == VK_NULL_HANDLE) return false;
  VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  stage.stage = VK_SHADER_STAGE_VERTEX_BIT; stage.module = module; stage.pName = "main";
  VkVertexInputBindingDescription binding{0, static_cast<std::uint32_t>(sizeof(Vertex)), VK_VERTEX_INPUT_RATE_VERTEX};
  VkVertexInputAttributeDescription attribute{0, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, position))};
  VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vertexInput.vertexBindingDescriptionCount = 1; vertexInput.pVertexBindingDescriptions = &binding;
  vertexInput.vertexAttributeDescriptionCount = 1; vertexInput.pVertexAttributeDescriptions = &attribute;
  VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport.viewportCount = 1; viewport.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL; raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; raster.depthBiasEnable = VK_TRUE;
  raster.depthBiasConstantFactor = 1.25F; raster.depthBiasSlopeFactor = 1.75F; raster.lineWidth = 1.0F;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth.depthTestEnable = VK_TRUE; depth.depthWriteEnable = VK_TRUE; depth.depthCompareOp = VK_COMPARE_OP_LESS;
  VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size()); dynamic.pDynamicStates = dynamicStates.data();
  VkPushConstantRange push{}; push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT; push.size = sizeof(glm::mat4);
  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.pushConstantRangeCount = 1; layout.pPushConstantRanges = &push;
  bool ok = checkVk(vkCreatePipelineLayout(device_, &layout, nullptr, &shadowPipelineLayout_), "vkCreatePipelineLayout(shadow)");
  if (ok) {
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = 1; info.pStages = &stage; info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &assembly; info.pViewportState = &viewport; info.pRasterizationState = &raster;
    info.pMultisampleState = &ms; info.pDepthStencilState = &depth; info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic; info.layout = shadowPipelineLayout_; info.renderPass = shadowRenderPass_;
    ok = checkVk(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &shadowPipeline_),
                 "vkCreateGraphicsPipelines(shadow)");
  }
  vkDestroyShaderModule(device_, module, nullptr);
  return ok;
}

bool VulkanContext::createRenderPass() {
  std::array<VkAttachmentDescription, 4> sceneAttachments{};
  for (std::uint32_t attachment = 0; attachment < 3U; ++attachment) {
    sceneAttachments[attachment].format = hdrFormat_;
    sceneAttachments[attachment].samples = VK_SAMPLE_COUNT_1_BIT;
    sceneAttachments[attachment].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    sceneAttachments[attachment].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    sceneAttachments[attachment].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    sceneAttachments[attachment].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    sceneAttachments[attachment].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    sceneAttachments[attachment].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  }
  sceneAttachments[3].format = depthFormat_;
  sceneAttachments[3].samples = VK_SAMPLE_COUNT_1_BIT;
  sceneAttachments[3].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  sceneAttachments[3].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  sceneAttachments[3].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  sceneAttachments[3].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  sceneAttachments[3].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  sceneAttachments[3].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

  const std::array<VkAttachmentReference, 3> colorRefs{{
    {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
    {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
    {2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}
  }};
  VkAttachmentReference depthRef{3, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sceneSubpass{};
  sceneSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sceneSubpass.colorAttachmentCount = static_cast<std::uint32_t>(colorRefs.size());
  sceneSubpass.pColorAttachments = colorRefs.data();
  sceneSubpass.pDepthStencilAttachment = &depthRef;

  std::array<VkSubpassDependency, 2> sceneDeps{};
  sceneDeps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  sceneDeps[0].dstSubpass = 0;
  sceneDeps[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                              VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  sceneDeps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
  sceneDeps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
  sceneDeps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

  sceneDeps[1].srcSubpass = 0;
  sceneDeps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  sceneDeps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  sceneDeps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  sceneDeps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
  sceneDeps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

  VkRenderPassCreateInfo sceneInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  sceneInfo.attachmentCount = static_cast<std::uint32_t>(sceneAttachments.size());
  sceneInfo.pAttachments = sceneAttachments.data();
  sceneInfo.subpassCount = 1;
  sceneInfo.pSubpasses = &sceneSubpass;
  sceneInfo.dependencyCount = static_cast<std::uint32_t>(sceneDeps.size());
  sceneInfo.pDependencies = sceneDeps.data();
  if (!checkVk(vkCreateRenderPass(device_, &sceneInfo, nullptr, &sceneRenderPass_),
               "vkCreateRenderPass(HDR scene + G-buffer)")) return false;

  VkAttachmentDescription presentAttachment{};
  presentAttachment.format = swapchainImageFormat_; presentAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
  presentAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; presentAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  presentAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; presentAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  presentAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; presentAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  VkAttachmentReference presentRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription presentSubpass{}; presentSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  presentSubpass.colorAttachmentCount = 1; presentSubpass.pColorAttachments = &presentRef;
  VkSubpassDependency presentDep{}; presentDep.srcSubpass = VK_SUBPASS_EXTERNAL; presentDep.dstSubpass = 0;
  presentDep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  presentDep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  presentDep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  VkRenderPassCreateInfo presentInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  presentInfo.attachmentCount = 1; presentInfo.pAttachments = &presentAttachment;
  presentInfo.subpassCount = 1; presentInfo.pSubpasses = &presentSubpass;
  presentInfo.dependencyCount = 1; presentInfo.pDependencies = &presentDep;
  return checkVk(vkCreateRenderPass(device_, &presentInfo, nullptr, &renderPass_), "vkCreateRenderPass(presentation)");
}

bool VulkanContext::loadShader(const std::filesystem::path& path, std::vector<std::uint32_t>& code) const {
  std::ifstream file(path, std::ios::ate | std::ios::binary);
  if (!file.is_open()) {
    std::cerr << "Could not open shader bytecode: " << path.string() << '\n';
    return false;
  }
  const auto position = file.tellg();
  if (position <= 0) {
    std::cerr << "Shader bytecode is empty: " << path.string() << '\n';
    return false;
  }
  const auto byteCount = static_cast<std::streamsize>(position);
  if ((byteCount % static_cast<std::streamsize>(sizeof(std::uint32_t))) != 0) {
    std::cerr << "Shader bytecode has an invalid size: " << path.string() << '\n';
    return false;
  }
  code.resize(static_cast<std::size_t>(byteCount) / sizeof(std::uint32_t));
  file.seekg(0);
  file.read(reinterpret_cast<char*>(code.data()), byteCount);
  if (!file) {
    std::cerr << "Failed while reading shader bytecode: " << path.string() << '\n';
    return false;
  }
  return true;
}

bool VulkanContext::createGraphicsPipeline() {
  std::vector<std::uint32_t> vertexCode;
  std::vector<std::uint32_t> fragmentCode;
  const auto shaderDirectory = executableDirectory() / L"shaders";
  if (!loadShader(shaderDirectory / L"basic.vert.spv", vertexCode) ||
      !loadShader(shaderDirectory / L"basic.frag.spv", fragmentCode)) return false;

  const VkShaderModule vertexModule = createShaderModule(device_, vertexCode);
  if (vertexModule == VK_NULL_HANDLE) {
    std::cerr << "Failed to create vertex shader module.\n";
    return false;
  }
  const VkShaderModule fragmentModule = createShaderModule(device_, fragmentCode);
  if (fragmentModule == VK_NULL_HANDLE) {
    vkDestroyShaderModule(device_, vertexModule, nullptr);
    std::cerr << "Failed to create fragment shader module.\n";
    return false;
  }

  VkPipelineShaderStageCreateInfo vertexStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vertexStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
  vertexStage.module = vertexModule;
  vertexStage.pName = "main";
  VkPipelineShaderStageCreateInfo fragmentStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fragmentStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  fragmentStage.module = fragmentModule;
  fragmentStage.pName = "main";
  const std::array stages{vertexStage, fragmentStage};

  VkVertexInputBindingDescription binding{};
  binding.binding = 0;
  binding.stride = sizeof(Vertex);
  binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  std::array<VkVertexInputAttributeDescription, 5> attributes{};
  attributes[0].location = 0;
  attributes[0].binding = 0;
  attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
  attributes[0].offset = static_cast<std::uint32_t>(offsetof(Vertex, position));
  attributes[1].location = 1;
  attributes[1].binding = 0;
  attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
  attributes[1].offset = static_cast<std::uint32_t>(offsetof(Vertex, color));
  attributes[2].location = 2;
  attributes[2].binding = 0;
  attributes[2].format = VK_FORMAT_R32G32B32_SFLOAT;
  attributes[2].offset = static_cast<std::uint32_t>(offsetof(Vertex, normal));
  attributes[3].location = 3;
  attributes[3].binding = 0;
  attributes[3].format = VK_FORMAT_R32G32_SFLOAT;
  attributes[3].offset = static_cast<std::uint32_t>(offsetof(Vertex, texCoord));
  attributes[4].location = 4;
  attributes[4].binding = 0;
  attributes[4].format = VK_FORMAT_R32G32B32A32_SFLOAT;
  attributes[4].offset = static_cast<std::uint32_t>(offsetof(Vertex, tangent));

  VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vertexInput.vertexBindingDescriptionCount = 1;
  vertexInput.pVertexBindingDescriptions = &binding;
  vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
  vertexInput.pVertexAttributeDescriptions = attributes.data();

  VkPipelineInputAssemblyStateCreateInfo inputAssembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo viewportState{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewportState.viewportCount = 1;
  viewportState.scissorCount = 1;

  VkPipelineRasterizationStateCreateInfo rasterizer{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rasterizer.depthClampEnable = VK_FALSE;
  rasterizer.rasterizerDiscardEnable = VK_FALSE;
  rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
  rasterizer.cullMode = VK_CULL_MODE_NONE;
  rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rasterizer.depthBiasEnable = VK_FALSE;
  rasterizer.lineWidth = 1.0F;

  VkPipelineMultisampleStateCreateInfo multisampling{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineDepthStencilStateCreateInfo depthStencil{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depthStencil.depthTestEnable = VK_TRUE;
  depthStencil.depthWriteEnable = VK_TRUE;
  depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;
  depthStencil.depthBoundsTestEnable = VK_FALSE;
  depthStencil.stencilTestEnable = VK_FALSE;

  std::array<VkPipelineColorBlendAttachmentState, 3> blendAttachments{};
  for (auto& attachment : blendAttachments) {
    attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    attachment.blendEnable = VK_FALSE;
  }
  VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blending.logicOpEnable = VK_FALSE;
  blending.attachmentCount = static_cast<std::uint32_t>(blendAttachments.size());
  blending.pAttachments = blendAttachments.data();

  const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
  dynamic.pDynamicStates = dynamicStates.data();

  VkPushConstantRange pushRange{};
  pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  pushRange.offset = 0;
  pushRange.size = sizeof(TransformPushConstants);
  VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layoutInfo.setLayoutCount = 1;
  layoutInfo.pSetLayouts = &drawDescriptorSetLayout_;
  layoutInfo.pushConstantRangeCount = 1;
  layoutInfo.pPushConstantRanges = &pushRange;

  bool success = checkVk(vkCreatePipelineLayout(device_, &layoutInfo, nullptr, &pipelineLayout_),
                         "vkCreatePipelineLayout");
  if (success) {
    VkGraphicsPipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipelineInfo.stageCount = static_cast<std::uint32_t>(stages.size());
    pipelineInfo.pStages = stages.data();
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &blending;
    pipelineInfo.pDynamicState = &dynamic;
    pipelineInfo.layout = pipelineLayout_;
    pipelineInfo.renderPass = sceneRenderPass_;
    pipelineInfo.subpass = 0;
    success = checkVk(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo,
                                                 nullptr, &graphicsPipeline_),
                      "vkCreateGraphicsPipelines");
  }

  vkDestroyShaderModule(device_, fragmentModule, nullptr);
  vkDestroyShaderModule(device_, vertexModule, nullptr);
  return success;
}


bool VulkanContext::createSkyPipeline() {
  std::vector<std::uint32_t> vertexCode;
  std::vector<std::uint32_t> fragmentCode;
  const auto shaderDirectory = executableDirectory() / L"shaders";
  if (!loadShader(shaderDirectory / L"sky.vert.spv", vertexCode) ||
      !loadShader(shaderDirectory / L"sky.frag.spv", fragmentCode)) return false;

  const VkShaderModule vertexModule = createShaderModule(device_, vertexCode);
  if (vertexModule == VK_NULL_HANDLE) return false;
  const VkShaderModule fragmentModule = createShaderModule(device_, fragmentCode);
  if (fragmentModule == VK_NULL_HANDLE) {
    vkDestroyShaderModule(device_, vertexModule, nullptr);
    return false;
  }

  VkPipelineShaderStageCreateInfo vertexStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  vertexStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
  vertexStage.module = vertexModule;
  vertexStage.pName = "main";
  VkPipelineShaderStageCreateInfo fragmentStage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  fragmentStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  fragmentStage.module = fragmentModule;
  fragmentStage.pName = "main";
  const std::array stages{vertexStage, fragmentStage};

  VkPipelineVertexInputStateCreateInfo vertexInput{
    VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo inputAssembly{
    VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo viewportState{
    VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewportState.viewportCount = 1;
  viewportState.scissorCount = 1;

  VkPipelineRasterizationStateCreateInfo rasterizer{
    VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
  rasterizer.cullMode = VK_CULL_MODE_NONE;
  rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rasterizer.lineWidth = 1.0F;

  VkPipelineMultisampleStateCreateInfo multisampling{
    VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineDepthStencilStateCreateInfo depthStencil{
    VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depthStencil.depthTestEnable = VK_FALSE;
  depthStencil.depthWriteEnable = VK_FALSE;

  std::array<VkPipelineColorBlendAttachmentState, 3> blendAttachments{};
  blendAttachments[0].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                       VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  for (std::size_t i = 1; i < blendAttachments.size(); ++i) {
    blendAttachments[i].colorWriteMask = 0;
  }
  VkPipelineColorBlendStateCreateInfo blending{
    VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blending.attachmentCount = static_cast<std::uint32_t>(blendAttachments.size());
  blending.pAttachments = blendAttachments.data();

  const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
  dynamic.pDynamicStates = dynamicStates.data();

  VkPushConstantRange pushRange{};
  pushRange.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  pushRange.offset = 0;
  pushRange.size = sizeof(SkyPushConstants);
  VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layoutInfo.setLayoutCount = 1;
  layoutInfo.pSetLayouts = &drawDescriptorSetLayout_;
  layoutInfo.pushConstantRangeCount = 1;
  layoutInfo.pPushConstantRanges = &pushRange;

  bool success = checkVk(vkCreatePipelineLayout(device_, &layoutInfo, nullptr, &skyPipelineLayout_),
                         "vkCreatePipelineLayout(sky)");
  if (success) {
    VkGraphicsPipelineCreateInfo pipelineInfo{
      VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipelineInfo.stageCount = static_cast<std::uint32_t>(stages.size());
    pipelineInfo.pStages = stages.data();
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &blending;
    pipelineInfo.pDynamicState = &dynamic;
    pipelineInfo.layout = skyPipelineLayout_;
    pipelineInfo.renderPass = sceneRenderPass_;
    pipelineInfo.subpass = 0;
    success = checkVk(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo,
                                                 nullptr, &skyPipeline_),
                      "vkCreateGraphicsPipelines(sky)");
  }

  vkDestroyShaderModule(device_, fragmentModule, nullptr);
  vkDestroyShaderModule(device_, vertexModule, nullptr);
  return success;
}

bool VulkanContext::createFramebuffers() {
  swapchainFramebuffers_.resize(swapchainImageViews_.size(), VK_NULL_HANDLE);
  for (std::size_t i = 0; i < swapchainImageViews_.size(); ++i) {
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = renderPass_; info.attachmentCount = 1; info.pAttachments = &swapchainImageViews_[i];
    info.width = swapchainExtent_.width; info.height = swapchainExtent_.height; info.layers = 1;
    if (!checkVk(vkCreateFramebuffer(device_, &info, nullptr, &swapchainFramebuffers_[i]),
                 "vkCreateFramebuffer(presentation)")) return false;
  }
  return true;
}

bool VulkanContext::createSceneFramebuffers() {
  sceneFramebuffers_.resize(hdrImageViews_.size(), VK_NULL_HANDLE);
  for (std::size_t i = 0; i < hdrImageViews_.size(); ++i) {
    const std::array attachments{hdrImageViews_[i], gbufferNormalViews_[i],
                                 gbufferAlbedoViews_[i], depthImageViews_[i]};
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = sceneRenderPass_; info.attachmentCount = static_cast<std::uint32_t>(attachments.size());
    info.pAttachments = attachments.data(); info.width = swapchainExtent_.width;
    info.height = swapchainExtent_.height; info.layers = 1;
    if (!checkVk(vkCreateFramebuffer(device_, &info, nullptr, &sceneFramebuffers_[i]),
                 "vkCreateFramebuffer(HDR scene)")) return false;
  }
  return true;
}

bool VulkanContext::createCommandPool() {
  VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  info.queueFamilyIndex = graphicsFamily_;
  return checkVk(vkCreateCommandPool(device_, &info, nullptr, &commandPool_), "vkCreateCommandPool");
}

bool VulkanContext::createCommandBuffers() {
  VkCommandBufferAllocateInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  info.commandPool = commandPool_;
  info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  info.commandBufferCount = kFramesInFlight;
  return checkVk(vkAllocateCommandBuffers(device_, &info, commandBuffers_.data()),
                 "vkAllocateCommandBuffers");
}

bool VulkanContext::createSyncObjects() {
  VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

  for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
    if (!checkVk(vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &imageAvailableSemaphores_[i]),
                 "vkCreateSemaphore(imageAvailable)")) return false;
    if (!checkVk(vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &renderFinishedSemaphores_[i]),
                 "vkCreateSemaphore(renderFinished)")) return false;
    if (!checkVk(vkCreateFence(device_, &fenceInfo, nullptr, &inFlightFences_[i]),
                 "vkCreateFence")) return false;
  }
  return true;
}

bool VulkanContext::recordCommandBuffer(VkCommandBuffer commandBuffer, std::uint32_t imageIndex,
                                         float viewportAspect, const glm::vec4& viewportRect,
                                         std::span<const RenderInstance> instances, float exposureEv,
                                         const render::VolumetricCloudSettings& cloudSettings,
                                         float elapsedSeconds) {
  VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  if (!checkVk(vkBeginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer")) return false;

  const float framebufferWidth = static_cast<float>(swapchainExtent_.width);
  const float framebufferHeight = static_cast<float>(swapchainExtent_.height);
  const bool hasViewport = viewportRect.z > 1.0F && viewportRect.w > 1.0F;
  const float viewportX = hasViewport
    ? std::clamp(viewportRect.x, 0.0F, std::max(framebufferWidth - 1.0F, 0.0F)) : 0.0F;
  const float viewportY = hasViewport
    ? std::clamp(viewportRect.y, 0.0F, std::max(framebufferHeight - 1.0F, 0.0F)) : 0.0F;
  const float viewportRight = hasViewport
    ? std::clamp(viewportRect.x + viewportRect.z, viewportX + 1.0F, framebufferWidth) : framebufferWidth;
  const float viewportBottom = hasViewport
    ? std::clamp(viewportRect.y + viewportRect.w, viewportY + 1.0F, framebufferHeight) : framebufferHeight;

  VkViewport viewport{};
  viewport.x = viewportX; viewport.y = viewportY;
  viewport.width = viewportRight - viewportX; viewport.height = viewportBottom - viewportY;
  viewport.minDepth = 0.0F; viewport.maxDepth = 1.0F;
  const auto scissorX = static_cast<std::int32_t>(std::floor(viewportX));
  const auto scissorY = static_cast<std::int32_t>(std::floor(viewportY));
  const auto scissorRight = static_cast<std::uint32_t>(std::ceil(viewportRight));
  const auto scissorBottom = static_cast<std::uint32_t>(std::ceil(viewportBottom));
  VkRect2D viewportScissor{
    {scissorX, scissorY},
    {std::max(1U, scissorRight - static_cast<std::uint32_t>(scissorX)),
     std::max(1U, scissorBottom - static_cast<std::uint32_t>(scissorY))}
  };

  const float scaleX = static_cast<float>(screenSpaceExtent_.width) /
                       std::max(framebufferWidth, 1.0F);
  const float scaleY = static_cast<float>(screenSpaceExtent_.height) /
                       std::max(framebufferHeight, 1.0F);
  VkViewport screenSpaceViewport{};
  screenSpaceViewport.x = viewportX * scaleX;
  screenSpaceViewport.y = viewportY * scaleY;
  screenSpaceViewport.width = (viewportRight - viewportX) * scaleX;
  screenSpaceViewport.height = (viewportBottom - viewportY) * scaleY;
  screenSpaceViewport.minDepth = 0.0F;
  screenSpaceViewport.maxDepth = 1.0F;
  const auto screenScissorX = static_cast<std::int32_t>(std::floor(screenSpaceViewport.x));
  const auto screenScissorY = static_cast<std::int32_t>(std::floor(screenSpaceViewport.y));
  const auto screenScissorRight = static_cast<std::int32_t>(
    std::ceil(screenSpaceViewport.x + screenSpaceViewport.width));
  const auto screenScissorBottom = static_cast<std::int32_t>(
    std::ceil(screenSpaceViewport.y + screenSpaceViewport.height));
  VkRect2D screenSpaceScissor{
    {screenScissorX, screenScissorY},
    {static_cast<std::uint32_t>(std::max(1, screenScissorRight - screenScissorX)),
     static_cast<std::uint32_t>(std::max(1, screenScissorBottom - screenScissorY))}
  };

  const float fallbackAspect = framebufferWidth / std::max(framebufferHeight, 1.0F);
  const glm::mat4 viewProjection = camera_.viewProjection(
    viewportAspect > 0.01F ? viewportAspect : fallbackAspect);
  const VkDeviceSize vertexOffset = 0;

  // Cull only camera-invisible geometry. The shadow pass still evaluates all casters,
  // because objects outside the view can cast shadows into the visible camera frustum.
  const ViewFrustum cameraFrustum(viewProjection);
  std::vector<const RenderInstance*> visibleInstances;
  visibleInstances.reserve(instances.size());
  for (const auto& instance : instances) {
    const glm::vec3 localMin = instance.mesh ? instance.mesh->boundsMin : glm::vec3(-1.0F);
    const glm::vec3 localMax = instance.mesh ? instance.mesh->boundsMax : glm::vec3(1.0F);
    if (cameraFrustum.intersects(ViewFrustum::transformBounds(localMin, localMax, instance.model))) {
      visibleInstances.push_back(&instance);
    }
  }

  bool scenePassActive = false;
  bool presentationPassActive = false;
  RenderGraph frameGraph;
  if (!frameGraph.addPass({
    "Directional Shadow Map",
    {{"directionalShadowDepth", RenderResourceAccess::Write}},
    {},
    [this, commandBuffer, &instances, vertexOffset]() {
      for (std::uint32_t cascade = 0; cascade < kShadowCascadeCount; ++cascade) {
        VkClearValue shadowClear{};
        shadowClear.depthStencil = {1.0F, 0};
        VkRenderPassBeginInfo shadowInfo{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        shadowInfo.renderPass = shadowRenderPass_;
        shadowInfo.framebuffer = shadowFramebuffers_[cascade];
        shadowInfo.renderArea.offset = {0, 0};
        shadowInfo.renderArea.extent = shadowExtent_;
        shadowInfo.clearValueCount = 1;
        shadowInfo.pClearValues = &shadowClear;
        vkCmdBeginRenderPass(commandBuffer, &shadowInfo, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport shadowViewport{0.0F, 0.0F,
          static_cast<float>(shadowExtent_.width), static_cast<float>(shadowExtent_.height), 0.0F, 1.0F};
        VkRect2D shadowScissor{{0, 0}, shadowExtent_};
        vkCmdSetViewport(commandBuffer, 0, 1, &shadowViewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &shadowScissor);
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
        for (const auto& instance : instances) {
          if (!instance.castShadows || !instance.directionalLight.castShadows) continue;
          const TransformPushConstants transform{shadowViewProjections_[cascade] * instance.model};
          vkCmdPushConstants(commandBuffer, shadowPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT,
                             0, sizeof(TransformPushConstants), &transform);
          if (instance.mesh) {
            const auto mesh = importedMeshBuffers_.find(instance.entityId);
            if (mesh == importedMeshBuffers_.end()) {
              vkCmdEndRenderPass(commandBuffer);
              return false;
            }
            const VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(commandBuffer, 0, 1, &mesh->second.vertex, &offset);
            vkCmdBindIndexBuffer(commandBuffer, mesh->second.index, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(commandBuffer, mesh->second.indexCount, 1, 0, 0, 0);
          } else {
            vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer_, &vertexOffset);
            vkCmdBindIndexBuffer(commandBuffer, indexBuffer_, 0, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(commandBuffer, indexCount_, 1, 0, 0, 0);
          }
        }
        vkCmdEndRenderPass(commandBuffer);
      }
      return true;
    }
  })) {
    std::cerr << "Could not add directional shadow pass to the render graph.\n";
    return false;
  }

  if (!frameGraph.addPass({
    "Local Spot Shadow Maps",
    {{"localSpotShadowDepth", RenderResourceAccess::Write}},
    {},
    [this, commandBuffer, &instances, vertexOffset]() {
      const auto* localLights = !instances.empty() && instances.front().localLights
        ? instances.front().localLights.get() : nullptr;
      for (std::uint32_t slot = 0; slot < kMaxLocalSpotShadowCount; ++slot) {
        VkClearValue shadowClear{};
        shadowClear.depthStencil = {1.0F, 0};
        VkRenderPassBeginInfo shadowInfo{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        shadowInfo.renderPass = shadowRenderPass_;
        shadowInfo.framebuffer = localSpotShadowFramebuffers_[slot];
        shadowInfo.renderArea.offset = {0, 0};
        shadowInfo.renderArea.extent = localSpotShadowExtent_;
        shadowInfo.clearValueCount = 1;
        shadowInfo.pClearValues = &shadowClear;
        vkCmdBeginRenderPass(commandBuffer, &shadowInfo, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport shadowViewport{0.0F, 0.0F,
          static_cast<float>(localSpotShadowExtent_.width),
          static_cast<float>(localSpotShadowExtent_.height), 0.0F, 1.0F};
        VkRect2D shadowScissor{{0, 0}, localSpotShadowExtent_};
        vkCmdSetViewport(commandBuffer, 0, 1, &shadowViewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &shadowScissor);
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
        bool slotActive = false;
        if (localLights) {
          for (std::size_t lightIndex = 0;
               lightIndex < (std::min)(localLights->size(), kMaxLocalLights); ++lightIndex) {
            const auto& light = (*localLights)[lightIndex];
            if (localSpotShadowIndices_[lightIndex] != static_cast<std::int32_t>(slot) ||
                light.type != LocalLightType::Spot || !light.castShadows ||
                light.intensity <= 0.0F) continue;
            slotActive = true;
            break;
          }
        }
        if (slotActive) {
          for (const auto& instance : instances) {
            if (!instance.castShadows) continue;
            const TransformPushConstants transform{
              localSpotShadowViewProjections_[slot] * instance.model};
            vkCmdPushConstants(commandBuffer, shadowPipelineLayout_,
                               VK_SHADER_STAGE_VERTEX_BIT, 0,
                               sizeof(TransformPushConstants), &transform);
            if (instance.mesh) {
              const auto mesh = importedMeshBuffers_.find(instance.entityId);
              if (mesh == importedMeshBuffers_.end()) {
                vkCmdEndRenderPass(commandBuffer);
                return false;
              }
              const VkDeviceSize offset = 0;
              vkCmdBindVertexBuffers(commandBuffer, 0, 1, &mesh->second.vertex, &offset);
              vkCmdBindIndexBuffer(commandBuffer, mesh->second.index, 0, VK_INDEX_TYPE_UINT32);
              vkCmdDrawIndexed(commandBuffer, mesh->second.indexCount, 1, 0, 0, 0);
            } else {
              vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer_, &vertexOffset);
              vkCmdBindIndexBuffer(commandBuffer, indexBuffer_, 0, VK_INDEX_TYPE_UINT16);
              vkCmdDrawIndexed(commandBuffer, indexCount_, 1, 0, 0, 0);
            }
          }
        }
        vkCmdEndRenderPass(commandBuffer);
      }
      return true;
    }
  })) {
    std::cerr << "Could not add local spot shadow pass to the render graph.\n";
    return false;
  }

  if (!frameGraph.addPass({
    "Local Point Shadow Maps",
    {{"localPointShadowDepth", RenderResourceAccess::Write}},
    {},
    [this, commandBuffer, &instances, vertexOffset]() {
      const auto* localLights = !instances.empty() && instances.front().localLights
        ? instances.front().localLights.get() : nullptr;
      for (std::uint32_t layer = 0;
           layer < kMaxLocalPointShadowCount * kCubeShadowFaceCount; ++layer) {
        const std::uint32_t shadowSlot = layer / kCubeShadowFaceCount;
        bool slotActive = false;
        if (localLights) {
          for (std::size_t lightIndex = 0;
               lightIndex < (std::min)(localLights->size(), kMaxLocalLights); ++lightIndex) {
            const auto& light = (*localLights)[lightIndex];
            if (localPointShadowIndices_[lightIndex] == static_cast<std::int32_t>(shadowSlot) &&
                light.type == LocalLightType::Point && light.castShadows &&
                light.intensity > 0.0F) {
              slotActive = true;
              break;
            }
          }
        }

        VkClearValue shadowClear{};
        shadowClear.depthStencil = {1.0F, 0};
        VkRenderPassBeginInfo shadowInfo{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        shadowInfo.renderPass = shadowRenderPass_;
        shadowInfo.framebuffer = localPointShadowFramebuffers_[layer];
        shadowInfo.renderArea.offset = {0, 0};
        shadowInfo.renderArea.extent = localPointShadowExtent_;
        shadowInfo.clearValueCount = 1;
        shadowInfo.pClearValues = &shadowClear;
        vkCmdBeginRenderPass(commandBuffer, &shadowInfo, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport shadowViewport{0.0F, 0.0F,
          static_cast<float>(localPointShadowExtent_.width),
          static_cast<float>(localPointShadowExtent_.height), 0.0F, 1.0F};
        VkRect2D shadowScissor{{0, 0}, localPointShadowExtent_};
        vkCmdSetViewport(commandBuffer, 0, 1, &shadowViewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &shadowScissor);
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
        if (slotActive) {
          for (const auto& instance : instances) {
            if (!instance.castShadows) continue;
            const TransformPushConstants transform{
              localPointShadowViewProjections_[layer] * instance.model};
            vkCmdPushConstants(commandBuffer, shadowPipelineLayout_,
                               VK_SHADER_STAGE_VERTEX_BIT, 0,
                               sizeof(TransformPushConstants), &transform);
            if (instance.mesh) {
              const auto mesh = importedMeshBuffers_.find(instance.entityId);
              if (mesh == importedMeshBuffers_.end()) {
                vkCmdEndRenderPass(commandBuffer);
                return false;
              }
              const VkDeviceSize offset = 0;
              vkCmdBindVertexBuffers(commandBuffer, 0, 1, &mesh->second.vertex, &offset);
              vkCmdBindIndexBuffer(commandBuffer, mesh->second.index, 0, VK_INDEX_TYPE_UINT32);
              vkCmdDrawIndexed(commandBuffer, mesh->second.indexCount, 1, 0, 0, 0);
            } else {
              vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer_, &vertexOffset);
              vkCmdBindIndexBuffer(commandBuffer, indexBuffer_, 0, VK_INDEX_TYPE_UINT16);
              vkCmdDrawIndexed(commandBuffer, indexCount_, 1, 0, 0, 0);
            }
          }
        }
        vkCmdEndRenderPass(commandBuffer);
      }
      return true;
    }
  })) {
    std::cerr << "Could not add local point shadow pass to the render graph.\n";
    return false;
  }

  if (!frameGraph.addPass({
    "Opaque Geometry",
    {{"hdrSceneColor", RenderResourceAccess::Write},
     {"sceneDepth", RenderResourceAccess::Write},
     {"gbufferNormalRoughness", RenderResourceAccess::Write},
     {"gbufferAlbedoMetallic", RenderResourceAccess::Write},
     {"directionalShadowDepth", RenderResourceAccess::Read},
     {"localSpotShadowDepth", RenderResourceAccess::Read},
     {"localPointShadowDepth", RenderResourceAccess::Read}},
    {"Directional Shadow Map", "Local Spot Shadow Maps", "Local Point Shadow Maps"},
    [this, commandBuffer, &visibleInstances, &scenePassActive, &viewport, &viewportScissor,
     viewProjection, vertexOffset, imageIndex, cloudSettings, elapsedSeconds]() {
      VkClearValue sceneClear[4]{};
      sceneClear[0].color = {{0.025F, 0.035F, 0.060F, 1.0F}};
      sceneClear[1].color = {{0.0F, 0.0F, 0.0F, 0.0F}};
      sceneClear[2].color = {{0.0F, 0.0F, 0.0F, 0.0F}};
      sceneClear[3].depthStencil = {1.0F, 0};
      VkRenderPassBeginInfo sceneInfo{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      sceneInfo.renderPass = sceneRenderPass_;
      sceneInfo.framebuffer = sceneFramebuffers_[imageIndex];
      sceneInfo.renderArea.offset = {0, 0};
      sceneInfo.renderArea.extent = swapchainExtent_;
      sceneInfo.clearValueCount = 4;
      sceneInfo.pClearValues = sceneClear;
      vkCmdBeginRenderPass(commandBuffer, &sceneInfo, VK_SUBPASS_CONTENTS_INLINE);
      scenePassActive = true;
      vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
      vkCmdSetScissor(commandBuffer, 0, 1, &viewportScissor);

      const auto skyUniform = drawUniformResources_.find(0);
      if (skyUniform == drawUniformResources_.end()) return false;
      const VkDescriptorSet skySet = skyUniform->second.descriptorSets[currentFrame_];
      SkyPushConstants skyData;
      skyData.inverseViewProjection = glm::inverse(viewProjection);
      const auto clouds = render::sanitizeCloudSettings(cloudSettings);
      skyData.cloudSettings = {
        clouds.enabled ? 1.0F : 0.0F, clouds.coverage, clouds.density, clouds.baseAltitude
      };
      skyData.cloudMotion = {
        clouds.thickness,
        clouds.windDirection.x * clouds.windSpeed,
        clouds.windDirection.y * clouds.windSpeed,
        clouds.detailScale
      };
      skyData.cloudLighting = {
        static_cast<float>(clouds.viewSteps), static_cast<float>(clouds.lightSteps),
        clouds.silverLining, std::max(elapsedSeconds, 0.0F)
      };
      skyData.cloudExtra = {clouds.ambientMultiplier, 0.0F, 0.0F, 0.0F};
      vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline_);
      vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              skyPipelineLayout_, 0, 1, &skySet, 0, nullptr);
      vkCmdPushConstants(commandBuffer, skyPipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT,
                         0, sizeof(SkyPushConstants), &skyData);
      vkCmdDraw(commandBuffer, 3, 1, 0, 0);

      vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, graphicsPipeline_);
      for (const auto* instancePointer : visibleInstances) {
        const auto& instance = *instancePointer;
        const auto uniform = drawUniformResources_.find(instance.entityId);
        if (uniform == drawUniformResources_.end()) return false;
        const TransformPushConstants transforms{viewProjection * instance.model};
        vkCmdPushConstants(commandBuffer, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT,
                           0, sizeof(TransformPushConstants), &transforms);
        const VkDescriptorSet drawSet = uniform->second.descriptorSets[currentFrame_];
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                pipelineLayout_, 0, 1, &drawSet, 0, nullptr);
        if (instance.mesh) {
          const auto mesh = importedMeshBuffers_.find(instance.entityId);
          if (mesh == importedMeshBuffers_.end()) return false;
          const VkDeviceSize offset = 0;
          vkCmdBindVertexBuffers(commandBuffer, 0, 1, &mesh->second.vertex, &offset);
          vkCmdBindIndexBuffer(commandBuffer, mesh->second.index, 0, VK_INDEX_TYPE_UINT32);
          vkCmdDrawIndexed(commandBuffer, mesh->second.indexCount, 1, 0, 0, 0);
        } else {
          vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer_, &vertexOffset);
          vkCmdBindIndexBuffer(commandBuffer, indexBuffer_, 0, VK_INDEX_TYPE_UINT16);
          vkCmdDrawIndexed(commandBuffer, indexCount_, 1, 0, 0, 0);
        }
      }
      const auto gridUniform = drawUniformResources_.find(0);
      if (gridIndexCount_ > 0 && gridUniform != drawUniformResources_.end()) {
        const TransformPushConstants gridTransforms{viewProjection};
        vkCmdPushConstants(commandBuffer, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT,
                           0, sizeof(TransformPushConstants), &gridTransforms);
        const VkDescriptorSet gridSet = gridUniform->second.descriptorSets[currentFrame_];
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                pipelineLayout_, 0, 1, &gridSet, 0, nullptr);
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer_, &vertexOffset);
        vkCmdBindIndexBuffer(commandBuffer, indexBuffer_, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(commandBuffer, gridIndexCount_, 1, gridFirstIndex_,
                         static_cast<std::int32_t>(gridVertexOffset_), 0);
      }
      return true;
    }
  })) {
    std::cerr << "Could not add opaque geometry pass to the render graph.\n";
    return false;
  }

  if (!frameGraph.addPass({
    "Depth Hierarchy",
    {{"sceneDepth", RenderResourceAccess::Read},
     {"depthHierarchy", RenderResourceAccess::Write}},
    {"Opaque Geometry"},
    [this, commandBuffer, imageIndex, &scenePassActive]() {
      if (scenePassActive) {
        vkCmdEndRenderPass(commandBuffer);
        scenePassActive = false;
      }
      if (imageIndex >= depthPyramids_.size()) return false;
      auto& pyramid = depthPyramids_[imageIndex];
      for (std::uint32_t mip = 0; mip < depthPyramidMipLevels_; ++mip) {
        const VkExtent2D extent{
          std::max(1U, screenSpaceExtent_.width >> mip),
          std::max(1U, screenSpaceExtent_.height >> mip)
        };
        VkClearValue clear{};
        clear.color = {{1.0F, 0.0F, 0.0F, 1.0F}};
        VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        info.renderPass = screenSpaceRenderPass_;
        info.framebuffer = pyramid.mipFramebuffers[mip];
        info.renderArea.offset = {0, 0};
        info.renderArea.extent = extent;
        info.clearValueCount = 1;
        info.pClearValues = &clear;
        vkCmdBeginRenderPass(commandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport mipViewport{0.0F, 0.0F, static_cast<float>(extent.width),
                               static_cast<float>(extent.height), 0.0F, 1.0F};
        VkRect2D mipScissor{{0, 0}, extent};
        vkCmdSetViewport(commandBuffer, 0, 1, &mipViewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &mipScissor);
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, depthPyramidPipeline_);
        const VkDescriptorSet descriptor = pyramid.buildDescriptorSets[mip];
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                depthPyramidPipelineLayout_, 0, 1, &descriptor, 0, nullptr);
        const std::int32_t sourceIsRange = mip == 0U ? 0 : 1;
        vkCmdPushConstants(commandBuffer, depthPyramidPipelineLayout_,
                           VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(sourceIsRange),
                           &sourceIsRange);
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
        vkCmdEndRenderPass(commandBuffer);
      }
      return true;
    }
  })) {
    std::cerr << "Could not add depth hierarchy pass to the render graph.\n";
    return false;
  }

  if (!frameGraph.addPass({
    "Screen-Space Reflections",
    {{"hdrSceneColor", RenderResourceAccess::Read},
     {"sceneDepth", RenderResourceAccess::Read},
     {"gbufferNormalRoughness", RenderResourceAccess::Read},
     {"gbufferAlbedoMetallic", RenderResourceAccess::Read},
     {"depthHierarchy", RenderResourceAccess::Read},
     {"ssrReflection", RenderResourceAccess::Write}},
    {"Depth Hierarchy"},
    [this, commandBuffer, imageIndex, &scenePassActive,
     &screenSpaceViewport, &screenSpaceScissor]() {
      if (scenePassActive) {
        vkCmdEndRenderPass(commandBuffer);
        scenePassActive = false;
      }
      if (imageIndex >= ssrTargets_.size() || imageIndex >= screenSpaceFrames_.size()) return false;
      VkClearValue clear{};
      clear.color = {{0.0F, 0.0F, 0.0F, 0.0F}};
      VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      info.renderPass = screenSpaceRenderPass_;
      info.framebuffer = ssrTargets_[imageIndex].framebuffer;
      info.renderArea.offset = {0, 0};
      info.renderArea.extent = screenSpaceExtent_;
      info.clearValueCount = 1;
      info.pClearValues = &clear;
      vkCmdBeginRenderPass(commandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);
      vkCmdSetViewport(commandBuffer, 0, 1, &screenSpaceViewport);
      vkCmdSetScissor(commandBuffer, 0, 1, &screenSpaceScissor);
      vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, ssrPipeline_);
      const VkDescriptorSet descriptor = screenSpaceFrames_[imageIndex].descriptorSet;
      vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              screenSpacePipelineLayout_, 0, 1, &descriptor, 0, nullptr);
      vkCmdDraw(commandBuffer, 3, 1, 0, 0);
      vkCmdEndRenderPass(commandBuffer);
      return true;
    }
  })) {
    std::cerr << "Could not add screen-space reflection pass to the render graph.\n";
    return false;
  }

  if (!frameGraph.addPass({
    "Screen-Space Global Illumination",
    {{"hdrSceneColor", RenderResourceAccess::Read},
     {"sceneDepth", RenderResourceAccess::Read},
     {"gbufferNormalRoughness", RenderResourceAccess::Read},
     {"gbufferAlbedoMetallic", RenderResourceAccess::Read},
     {"ssgiIndirectDiffuse", RenderResourceAccess::Write}},
    {"Opaque Geometry"},
    [this, commandBuffer, imageIndex, &scenePassActive,
     &screenSpaceViewport, &screenSpaceScissor]() {
      if (scenePassActive) {
        vkCmdEndRenderPass(commandBuffer);
        scenePassActive = false;
      }
      if (imageIndex >= ssgiTargets_.size() || imageIndex >= screenSpaceFrames_.size()) return false;
      VkClearValue clear{};
      clear.color = {{0.0F, 0.0F, 0.0F, 0.0F}};
      VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      info.renderPass = screenSpaceRenderPass_;
      info.framebuffer = ssgiTargets_[imageIndex].framebuffer;
      info.renderArea.offset = {0, 0};
      info.renderArea.extent = screenSpaceExtent_;
      info.clearValueCount = 1;
      info.pClearValues = &clear;
      vkCmdBeginRenderPass(commandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);
      vkCmdSetViewport(commandBuffer, 0, 1, &screenSpaceViewport);
      vkCmdSetScissor(commandBuffer, 0, 1, &screenSpaceScissor);
      vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, ssgiPipeline_);
      const VkDescriptorSet descriptor = screenSpaceFrames_[imageIndex].descriptorSet;
      vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              screenSpacePipelineLayout_, 0, 1, &descriptor, 0, nullptr);
      vkCmdDraw(commandBuffer, 3, 1, 0, 0);
      vkCmdEndRenderPass(commandBuffer);
      return true;
    }
  })) {
    std::cerr << "Could not add screen-space global illumination pass to the render graph.\n";
    return false;
  }

  if (!frameGraph.addPass({
    "ACES Tone Mapping",
    {{"hdrSceneColor", RenderResourceAccess::Read},
     {"ssrReflection", RenderResourceAccess::Read},
     {"ssgiIndirectDiffuse", RenderResourceAccess::Read},
     {"presentColor", RenderResourceAccess::Write}},
    {"Screen-Space Reflections", "Screen-Space Global Illumination"},
    [this, commandBuffer, imageIndex, &viewport, &viewportScissor,
     &scenePassActive, &presentationPassActive, exposureEv]() {
      if (scenePassActive) {
        vkCmdEndRenderPass(commandBuffer);
        scenePassActive = false;
      }
      VkClearValue clear{};
      clear.color = {{0.012F, 0.016F, 0.026F, 1.0F}};
      VkRenderPassBeginInfo presentInfo{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      presentInfo.renderPass = renderPass_;
      presentInfo.framebuffer = swapchainFramebuffers_[imageIndex];
      presentInfo.renderArea.offset = {0, 0};
      presentInfo.renderArea.extent = swapchainExtent_;
      presentInfo.clearValueCount = 1;
      presentInfo.pClearValues = &clear;
      vkCmdBeginRenderPass(commandBuffer, &presentInfo, VK_SUBPASS_CONTENTS_INLINE);
      presentationPassActive = true;
      vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
      vkCmdSetScissor(commandBuffer, 0, 1, &viewportScissor);
      vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, toneMapPipeline_);
      if (imageIndex >= toneMapDescriptorSets_.size()) return false;
      const VkDescriptorSet toneSet = toneMapDescriptorSets_[imageIndex];
      vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              toneMapPipelineLayout_, 0, 1, &toneSet, 0, nullptr);
      // The HDR target spans the full swapchain, but the editor scene occupies only
      // the central viewport rectangle. Sample exactly that sub-rectangle instead
      // of stretching the complete HDR image into the viewport (which caused the
      // severe crop/zoom artifact visible in the editor screenshot).
      const glm::vec4 uvTransform{
        viewport.x / static_cast<float>(swapchainExtent_.width),
        viewport.y / static_cast<float>(swapchainExtent_.height),
        viewport.width / static_cast<float>(swapchainExtent_.width),
        viewport.height / static_cast<float>(swapchainExtent_.height)
      };
      ToneMapPushConstants toneSettings{};
      toneSettings.swapchainIsSrgb = swapchainIsSrgb_ ? 1 : 0;
      toneSettings.exposureMultiplier = std::exp2(std::clamp(exposureEv, -10.0F, 10.0F));
      toneSettings.ssgiStrength = screenSpaceSettings_.indirectLightingEnabled
        ? screenSpaceSettings_.indirectStrength : 0.0F;
      toneSettings.ssrStrength = screenSpaceSettings_.reflectionsEnabled
        ? screenSpaceSettings_.reflectionStrength : 0.0F;
      toneSettings.viewportUvTransform = uvTransform;
      vkCmdPushConstants(commandBuffer, toneMapPipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT,
                         0, sizeof(ToneMapPushConstants), &toneSettings);
      vkCmdDraw(commandBuffer, 3, 1, 0, 0);
      return true;
    }
  })) {
    std::cerr << "Could not add ACES tone-mapping pass to the render graph.\n";
    return false;
  }
  if (!frameGraph.addPass({
    "Editor Overlay",
    {{"presentColor", RenderResourceAccess::ReadWrite}},
    {"ACES Tone Mapping"},
    [this, commandBuffer]() {
      if (imguiVulkanInitialized_) ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commandBuffer);
      return true;
    }
  })) {
    std::cerr << "Could not add editor overlay pass to the render graph.\n";
    return false;
  }

  std::string graphError;
  if (!frameGraph.compile(&graphError)) {
    std::cerr << "Render graph compilation failed: " << graphError << '\n';
    return false;
  }

  if (!frameGraph.execute(&graphError)) {
    std::cerr << "Render graph execution failed: " << graphError << '\n';
    if (presentationPassActive) vkCmdEndRenderPass(commandBuffer);
    else if (scenePassActive) vkCmdEndRenderPass(commandBuffer);
    return false;
  }
  vkCmdEndRenderPass(commandBuffer);
  return checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer");
}

void VulkanContext::updateCamera(GLFWwindow* window, float deltaSeconds,
                                 bool viewportHovered, const glm::vec3& focusPoint,
                                 float focusRadius) {
  if (!initialized_) return;
  const ImGuiIO& io = ImGui::GetIO();
  const bool allowKeyboard = viewportHovered && !io.WantTextInput;
  camera_.update(window, deltaSeconds, allowKeyboard, viewportHovered,
                 viewportHovered ? io.MouseWheel : 0.0F, focusPoint, focusRadius);
}

bool VulkanContext::drawFrame(GLFWwindow* window, bool framebufferResized,
                              float viewportAspect, const glm::vec4& viewportRect,
                              std::span<const RenderInstance> instances, float exposureEv,
                              const render::ShadowSettings& shadowSettings,
                              const render::ScreenSpaceSettings& screenSpaceSettings,
                              const render::VolumetricCloudSettings& cloudSettings,
                              const std::filesystem::path& environmentHdrPath,
                              float environmentIntensity,float environmentRotationDegrees,
                              render::IblQualityPreset environmentIblQuality,
                              float elapsedSeconds) {
  if (!initialized_) return false;
  shadowSettings_ = render::sanitizeShadowSettings(shadowSettings);
  screenSpaceSettings_ = render::sanitizeScreenSpaceSettings(screenSpaceSettings);
  const auto safeCloudSettings = render::sanitizeCloudSettings(cloudSettings);
  const auto safeIblQuality = render::sanitizeIblQualityPreset(environmentIblQuality);
  environmentIntensity_ = std::isfinite(environmentIntensity)
    ? std::clamp(environmentIntensity, 0.0F, 8.0F) : 1.0F;
  environmentRotationRadians_ = std::isfinite(environmentRotationDegrees)
    ? std::clamp(environmentRotationDegrees, -180.0F, 180.0F) *
        0.01745329251994329577F
    : 0.0F;

  const std::uint32_t requestedShadowResolution =
    render::shadowResolutionForQuality(shadowSettings_);
  if (requestedShadowResolution != shadowExtent_.width ||
      requestedShadowResolution != shadowExtent_.height) {
    if (!checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(shadow quality change)")) return false;
    cleanupShadowResources();
    shadowExtent_ = {requestedShadowResolution, requestedShadowResolution};
    if (!createShadowResources() || !createShadowRenderPass() ||
        !createShadowFramebuffer() || !createShadowPipeline() ||
        !refreshShadowDescriptors()) {
      std::cerr << "Failed to rebuild directional shadow resources at "
                << requestedShadowResolution << "x" << requestedShadowResolution
                << ". Rendering is stopped rather than using stale descriptors.\n";
      return false;
    }
  }

  glm::vec3 lightDirection = instances.empty()
    ? glm::vec3(-0.4F, -1.0F, -0.3F)
    : instances.front().directionalLight.direction;
  if (glm::dot(lightDirection, lightDirection) < 0.0001F) lightDirection = {-0.4F, -1.0F, -0.3F};
  lightDirection = glm::normalize(lightDirection);
  const glm::vec3 cameraPosition = camera_.position();
  const glm::vec3 cameraForward = glm::normalize(camera_.forward());
  const glm::vec3 cameraRight = glm::normalize(camera_.right());
  const glm::vec3 cameraUp = glm::normalize(camera_.up());
  const float aspect = std::max(viewportAspect, 0.01F);
  constexpr float nearPlane = 0.1F;
  const float farPlane = shadowSettings_.maxDistance;
  constexpr float tanHalfFov = 0.57735026919F; // tan(60 degrees / 2)
  shadowCascadeSplits_ = render::calculateShadowCascadeSplits(
    nearPlane, farPlane, shadowSettings_.splitLambda);
  const glm::vec3 lightUp = std::abs(glm::dot(lightDirection, glm::vec3(0.0F, 1.0F, 0.0F))) > 0.98F
    ? glm::vec3(0.0F, 0.0F, 1.0F) : glm::vec3(0.0F, 1.0F, 0.0F);
  for (std::uint32_t cascade = 0; cascade < kShadowCascadeCount; ++cascade) {
    const float split = shadowCascadeSplits_[static_cast<glm::length_t>(cascade)];
    const float cascadeNear = render::calculateShadowCascadeNearPlane(
      cascade, shadowCascadeSplits_, nearPlane, shadowSettings_.cascadeBlend);

    std::array<glm::vec3, 8> frustumCorners{};
    std::size_t cornerIndex = 0;
    for (const float distance : {cascadeNear, split}) {
      const float halfHeight = distance * tanHalfFov;
      const float halfWidth = halfHeight * aspect;
      const glm::vec3 center = cameraPosition + cameraForward * distance;
      for (const float y : {-1.0F, 1.0F}) {
        for (const float x : {-1.0F, 1.0F}) {
          frustumCorners[cornerIndex++] = center + cameraRight * (x * halfWidth) +
                                          cameraUp * (y * halfHeight);
        }
      }
    }

    glm::vec3 center{0.0F};
    for (const auto& corner : frustumCorners) center += corner;
    center /= static_cast<float>(frustumCorners.size());

    float radius = 0.0F;
    for (const auto& corner : frustumCorners) {
      radius = std::max(radius, glm::length(corner - center));
    }
    radius = std::max(std::ceil(radius * 16.0F) / 16.0F, 1.0F);
    const glm::mat4 lightView = glm::lookAt(center - lightDirection * (radius * 2.5F),
                                            center, lightUp);

    // Snap the cascade center to shadow texels to suppress sub-pixel camera shimmer.
    const float worldUnitsPerTexel = (2.0F * radius) / static_cast<float>(shadowExtent_.width);
    shadowCascadeTexelWorldSize_[static_cast<glm::length_t>(cascade)] = worldUnitsPerTexel;
    const glm::vec4 centerInLightSpace = lightView * glm::vec4(center, 1.0F);
    const float snappedX = std::round(centerInLightSpace.x / worldUnitsPerTexel) * worldUnitsPerTexel;
    const float snappedY = std::round(centerInLightSpace.y / worldUnitsPerTexel) * worldUnitsPerTexel;
    glm::mat4 stableLightView = lightView;
    stableLightView[3][0] += snappedX - centerInLightSpace.x;
    stableLightView[3][1] += snappedY - centerInLightSpace.y;

    // Fit the depth interval to both this camera slice and every shadow caster
    // whose conservative world-space bounds can overlap the cascade in light XY.
    float minLightDepth = std::numeric_limits<float>::max();
    float maxLightDepth = 0.0F;
    for (const auto& corner : frustumCorners) {
      const glm::vec4 lightCorner = stableLightView * glm::vec4(corner, 1.0F);
      const float depth = -lightCorner.z;
      minLightDepth = std::min(minLightDepth, depth);
      maxLightDepth = std::max(maxLightDepth, depth);
    }
    for (const auto& instance : instances) {
      if (!instance.castShadows || !instance.directionalLight.castShadows) continue;
      glm::vec3 localCenter{0.0F};
      float localRadius = 1.7320508F;
      if (instance.mesh) {
        localCenter = (instance.mesh->boundsMin + instance.mesh->boundsMax) * 0.5F;
        localRadius = glm::length((instance.mesh->boundsMax - instance.mesh->boundsMin) * 0.5F);
      }
      const glm::vec3 worldCenter = glm::vec3(instance.model * glm::vec4(localCenter, 1.0F));
      const float scaleX = glm::length(glm::vec3(instance.model[0]));
      const float scaleY = glm::length(glm::vec3(instance.model[1]));
      const float scaleZ = glm::length(glm::vec3(instance.model[2]));
      const float worldRadius = localRadius * std::max({scaleX, scaleY, scaleZ});
      const glm::vec4 lightCenter = stableLightView * glm::vec4(worldCenter, 1.0F);
      if (std::abs(lightCenter.x) > radius + worldRadius ||
          std::abs(lightCenter.y) > radius + worldRadius) continue;
      const float depth = -lightCenter.z;
      if (depth + worldRadius <= 0.0F) continue;
      minLightDepth = std::min(minLightDepth, std::max(0.01F, depth - worldRadius));
      maxLightDepth = std::max(maxLightDepth, depth + worldRadius);
    }
    const float depthPadding = std::max(1.0F, radius * 0.08F);
    const float lightNear = std::max(0.01F, minLightDepth - depthPadding);
    const float lightFar = std::max(lightNear + 1.0F, maxLightDepth + depthPadding);
    glm::mat4 lightProjection = glm::ortho(-radius, radius, -radius, radius,
                                           lightNear, lightFar);
    lightProjection[1][1] *= -1.0F;
    shadowViewProjections_[cascade] = lightProjection * stableLightView;
  }

  localSpotShadowIndices_.fill(-1);
  localPointShadowIndices_.fill(-1);
  for (auto& matrix : localSpotShadowViewProjections_) matrix = glm::mat4(1.0F);
  for (auto& matrix : localPointShadowViewProjections_) matrix = glm::mat4(1.0F);
  if (!instances.empty() && instances.front().localLights) {
    const auto& localLights = *instances.front().localLights;
    std::uint32_t shadowSlot = 0;
    const std::size_t localLightCount = (std::min)(localLights.size(), kMaxLocalLights);
    for (std::size_t index = 0; index < localLightCount; ++index) {
      const auto& light = localLights[index];
      if (light.type != LocalLightType::Spot || !light.castShadows ||
          light.intensity <= 0.0F || shadowSlot >= kMaxLocalSpotShadowCount) continue;
      glm::vec3 direction = light.direction;
      const float directionLength = glm::length(direction);
      if (!std::isfinite(directionLength) || directionLength < 1.0e-5F)
        direction = {0.0F, -1.0F, 0.0F};
      else
        direction /= directionLength;
      const glm::vec3 up = std::abs(glm::dot(direction, glm::vec3(0.0F, 1.0F, 0.0F))) > 0.98F
        ? glm::vec3(0.0F, 0.0F, 1.0F) : glm::vec3(0.0F, 1.0F, 0.0F);
      const float farPlane = std::max(light.range, 0.1F);
      const float nearPlane = std::min(0.05F, farPlane * 0.25F);
      const float fieldOfView = std::clamp(light.outerConeDegrees * 2.0F, 2.0F, 178.0F);
      glm::mat4 projection = glm::perspective(glm::radians(fieldOfView), 1.0F,
                                               nearPlane, farPlane);
      projection[1][1] *= -1.0F;
      const glm::mat4 view = glm::lookAt(light.position, light.position + direction, up);
      localSpotShadowViewProjections_[shadowSlot] = projection * view;
      localSpotShadowIndices_[index] = static_cast<std::int32_t>(shadowSlot);
      ++shadowSlot;
    }
  }

  if (!instances.empty() && instances.front().localLights) {
    const auto& localLights = *instances.front().localLights;
    std::uint32_t shadowSlot = 0;
    const std::size_t localLightCount = (std::min)(localLights.size(), kMaxLocalLights);
    constexpr std::array<glm::vec3, 6> faceDirections{{
      {1.0F, 0.0F, 0.0F}, {-1.0F, 0.0F, 0.0F},
      {0.0F, 1.0F, 0.0F}, {0.0F, -1.0F, 0.0F},
      {0.0F, 0.0F, 1.0F}, {0.0F, 0.0F, -1.0F}
    }};
    constexpr std::array<glm::vec3, 6> faceUp{{
      {0.0F, -1.0F, 0.0F}, {0.0F, -1.0F, 0.0F},
      {0.0F, 0.0F, 1.0F}, {0.0F, 0.0F, -1.0F},
      {0.0F, -1.0F, 0.0F}, {0.0F, -1.0F, 0.0F}
    }};
    for (std::size_t index = 0; index < localLightCount; ++index) {
      const auto& light = localLights[index];
      if (light.type != LocalLightType::Point || !light.castShadows ||
          light.intensity <= 0.0F || shadowSlot >= kMaxLocalPointShadowCount) continue;
      const float farPlane = std::max(light.range, 0.1F);
      const float nearPlane = std::min(0.05F, farPlane * 0.25F);
      glm::mat4 projection = glm::perspective(glm::radians(90.0F), 1.0F,
                                               nearPlane, farPlane);
      projection[1][1] *= -1.0F;
      for (std::uint32_t face = 0; face < kCubeShadowFaceCount; ++face) {
        const std::uint32_t layer = shadowSlot * kCubeShadowFaceCount + face;
        const glm::mat4 view = glm::lookAt(
          light.position, light.position + faceDirections[face], faceUp[face]);
        localPointShadowViewProjections_[layer] = projection * view;
      }
      localPointShadowIndices_[index] = static_cast<std::int32_t>(shadowSlot);
      ++shadowSlot;
    }
  }

  if (!checkVk(vkWaitForFences(device_, 1, &inFlightFences_[currentFrame_], VK_TRUE,
                               std::numeric_limits<std::uint64_t>::max()), "vkWaitForFences")) return false;
  if (!ensureEnvironmentIbl(environmentHdrPath, safeIblQuality)) return false;

  std::unordered_set<std::uint64_t> activeImportedIds;
  std::unordered_set<std::uint64_t> activeDrawIds{0}; // Reserved uniform data for the editor grid.
  bool resourcesChanged = false;

  for (const auto& instance : instances) {
    activeDrawIds.insert(instance.entityId);
    if (!drawUniformResources_.contains(instance.entityId)) resourcesChanged = true;

    if (!instance.mesh) continue;
    activeImportedIds.insert(instance.entityId);
    const auto found = importedMeshBuffers_.find(instance.entityId);
    if (found == importedMeshBuffers_.end() || found->second.source != instance.mesh.get()) {
      resourcesChanged = true;
    }
  }

  for (const auto& [entityId, buffers] : importedMeshBuffers_) {
    (void)buffers;
    if (!activeImportedIds.contains(entityId)) resourcesChanged = true;
  }
  for (const auto& [entityId, resources] : drawUniformResources_) {
    (void)resources;
    if (!activeDrawIds.contains(entityId)) resourcesChanged = true;
  }

  if (resourcesChanged &&
      !checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(scene resource update)")) {
    return false;
  }

  for (auto it = importedMeshBuffers_.begin(); it != importedMeshBuffers_.end();) {
    if (!activeImportedIds.contains(it->first)) {
      auto& buffers = it->second;
      if (buffers.vertex != VK_NULL_HANDLE) vkDestroyBuffer(device_, buffers.vertex, nullptr);
      if (buffers.vertexMemory != VK_NULL_HANDLE) vkFreeMemory(device_, buffers.vertexMemory, nullptr);
      if (buffers.index != VK_NULL_HANDLE) vkDestroyBuffer(device_, buffers.index, nullptr);
      if (buffers.indexMemory != VK_NULL_HANDLE) vkFreeMemory(device_, buffers.indexMemory, nullptr);
      it = importedMeshBuffers_.erase(it);
    } else {
      ++it;
    }
  }

  for (auto it = drawUniformResources_.begin(); it != drawUniformResources_.end();) {
    if (!activeDrawIds.contains(it->first)) {
      const auto entityId = it->first;
      ++it;
      destroyDrawUniformResources(entityId);
    } else {
      ++it;
    }
  }

  for (const auto& instance : instances) {
    if (!ensureDrawUniformResources(instance.entityId) ||
        !updateDrawUniform(instance, currentFrame_) ||
        !updateDrawTextureDescriptors(instance, currentFrame_)) {
      return false;
    }
    if (instance.mesh && !ensureImportedMeshBuffers(instance)) return false;
  }

  RenderInstance gridInstance;
  gridInstance.entityId = 0;
  gridInstance.material.shadingModel = ShadingModel::Unlit;
  gridInstance.material.baseColor = glm::vec4(1.0F);
  // The reserved sky descriptor reuses this uniform buffer. Mirror the active
  // scene light here so volumetric clouds, object shading and CSM share one sun.
  gridInstance.directionalLight = instances.empty()
    ? DirectionalLightComponent{}
    : instances.front().directionalLight;
  if (!ensureDrawUniformResources(gridInstance.entityId) ||
      !updateDrawUniform(gridInstance, currentFrame_) ||
      !updateDrawTextureDescriptors(gridInstance, currentFrame_)) {
    return false;
  }

  std::uint32_t imageIndex = 0;
  const VkResult acquireResult = vkAcquireNextImageKHR(
    device_, swapchain_, std::numeric_limits<std::uint64_t>::max(),
    imageAvailableSemaphores_[currentFrame_], VK_NULL_HANDLE, &imageIndex);

  if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR) return recreateSwapchain(window);
  if (acquireResult != VK_SUCCESS && acquireResult != VK_SUBOPTIMAL_KHR) {
    return checkVk(acquireResult, "vkAcquireNextImageKHR");
  }
  if (!updateScreenSpaceResources(imageIndex, viewportRect, screenSpaceSettings_)) return false;

  if (!checkVk(vkResetFences(device_, 1, &inFlightFences_[currentFrame_]), "vkResetFences")) return false;
  if (!checkVk(vkResetCommandBuffer(commandBuffers_[currentFrame_], 0), "vkResetCommandBuffer")) return false;
  if (!recordCommandBuffer(commandBuffers_[currentFrame_], imageIndex, viewportAspect, viewportRect,
                           instances, exposureEv, safeCloudSettings, elapsedSeconds)) return false;

  const VkPipelineStageFlags waitStages[] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
  VkSubmitInfo submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submitInfo.waitSemaphoreCount = 1;
  submitInfo.pWaitSemaphores = &imageAvailableSemaphores_[currentFrame_];
  submitInfo.pWaitDstStageMask = waitStages;
  submitInfo.commandBufferCount = 1;
  submitInfo.pCommandBuffers = &commandBuffers_[currentFrame_];
  submitInfo.signalSemaphoreCount = 1;
  submitInfo.pSignalSemaphores = &renderFinishedSemaphores_[currentFrame_];
  if (!checkVk(vkQueueSubmit(graphicsQueue_, 1, &submitInfo, inFlightFences_[currentFrame_]),
               "vkQueueSubmit")) return false;

  // Publish this frame as the next temporal SSGI source. Queue submission order
  // guarantees that the following frame reads these images after this write.
  previousSsgiHistoryImageIndex_ = imageIndex;
  previousViewProjection_ = camera_.viewProjection(std::max(viewportAspect, 0.01F));
  const float historyWidth = static_cast<float>(swapchainExtent_.width);
  const float historyHeight = static_cast<float>(swapchainExtent_.height);
  previousViewportUvTransform_ = {
    std::clamp(viewportRect.x / std::max(historyWidth, 1.0F), 0.0F, 1.0F),
    std::clamp(viewportRect.y / std::max(historyHeight, 1.0F), 0.0F, 1.0F),
    std::clamp(viewportRect.z / std::max(historyWidth, 1.0F), 0.0F, 1.0F),
    std::clamp(viewportRect.w / std::max(historyHeight, 1.0F), 0.0F, 1.0F)
  };
  hasSsgiHistory_ = screenSpaceSettings_.indirectLightingEnabled &&
                    screenSpaceSettings_.indirectStrength > 0.0F;
  ++screenSpaceFrameIndex_;

  VkPresentInfoKHR presentInfo{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  presentInfo.waitSemaphoreCount = 1;
  presentInfo.pWaitSemaphores = &renderFinishedSemaphores_[currentFrame_];
  presentInfo.swapchainCount = 1;
  presentInfo.pSwapchains = &swapchain_;
  presentInfo.pImageIndices = &imageIndex;
  const VkResult presentResult = vkQueuePresentKHR(presentQueue_, &presentInfo);
  if (presentResult != VK_SUCCESS && presentResult != VK_SUBOPTIMAL_KHR &&
      presentResult != VK_ERROR_OUT_OF_DATE_KHR) return checkVk(presentResult, "vkQueuePresentKHR");

  if (framebufferResized || acquireResult == VK_SUBOPTIMAL_KHR ||
      presentResult == VK_SUBOPTIMAL_KHR || presentResult == VK_ERROR_OUT_OF_DATE_KHR) {
    if (!recreateSwapchain(window)) return false;
  }

  currentFrame_ = (currentFrame_ + 1) % kFramesInFlight;
  return true;
}

bool VulkanContext::recreateSwapchain(GLFWwindow* window) {
  int width = 0;
  int height = 0;
  glfwGetFramebufferSize(window, &width, &height);
  while ((width == 0 || height == 0) && glfwWindowShouldClose(window) == GLFW_FALSE) {
    glfwWaitEvents();
    glfwGetFramebufferSize(window, &width, &height);
  }
  if (glfwWindowShouldClose(window) == GLFW_TRUE) return true;
  if (!checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(swapchain resize)")) return false;
  shutdownImGuiRenderer();
  cleanupSwapchain();
  const bool recreated =
    createSwapchain(window) && createImageViews() && createDepthResources() &&
    createHdrResources() && createRenderPass() && createFramebuffers() &&
    createSceneFramebuffers() && createGraphicsPipeline() && createSkyPipeline() &&
    createScreenSpaceResources() && createToneMappingResources() && createToneMappingPipeline();
  return recreated && initializeImGuiRenderer();
}

void VulkanContext::cleanupDepthResources() {
  for (const auto view : depthImageViews_) {
    if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
  }
  depthImageViews_.clear();

  for (const auto image : depthImages_) {
    if (image != VK_NULL_HANDLE) vkDestroyImage(device_, image, nullptr);
  }
  depthImages_.clear();

  for (const auto memory : depthImageMemories_) {
    if (memory != VK_NULL_HANDLE) vkFreeMemory(device_, memory, nullptr);
  }
  depthImageMemories_.clear();
  depthFormat_ = VK_FORMAT_UNDEFINED;
}

void VulkanContext::cleanupHdrResources() {
  if (hdrSampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(device_, hdrSampler_, nullptr);
    hdrSampler_ = VK_NULL_HANDLE;
  }
  const auto destroyImages = [this](
      std::vector<VkImageView>& views,
      std::vector<VkImage>& images,
      std::vector<VkDeviceMemory>& memories) {
    for (const auto view : views) if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
    views.clear();
    for (const auto image : images) if (image != VK_NULL_HANDLE) vkDestroyImage(device_, image, nullptr);
    images.clear();
    for (const auto memory : memories) if (memory != VK_NULL_HANDLE) vkFreeMemory(device_, memory, nullptr);
    memories.clear();
  };
  destroyImages(gbufferNormalViews_, gbufferNormalImages_, gbufferNormalMemories_);
  destroyImages(gbufferAlbedoViews_, gbufferAlbedoImages_, gbufferAlbedoMemories_);
  destroyImages(hdrImageViews_, hdrImages_, hdrImageMemories_);
  hdrFormat_ = VK_FORMAT_UNDEFINED;
}

void VulkanContext::cleanupShadowResources() {
  for (auto& framebuffer : localSpotShadowFramebuffers_) {
    if (framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, framebuffer, nullptr);
    framebuffer = VK_NULL_HANDLE;
  }
  for (auto& framebuffer : localPointShadowFramebuffers_) {
    if (framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, framebuffer, nullptr);
    framebuffer = VK_NULL_HANDLE;
  }
  for (auto& framebuffer : shadowFramebuffers_) {
    if (framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, framebuffer, nullptr);
    framebuffer = VK_NULL_HANDLE;
  }
  if (shadowPipeline_ != VK_NULL_HANDLE) {
    vkDestroyPipeline(device_, shadowPipeline_, nullptr);
    shadowPipeline_ = VK_NULL_HANDLE;
  }
  if (shadowPipelineLayout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(device_, shadowPipelineLayout_, nullptr);
    shadowPipelineLayout_ = VK_NULL_HANDLE;
  }
  if (shadowRenderPass_ != VK_NULL_HANDLE) {
    vkDestroyRenderPass(device_, shadowRenderPass_, nullptr);
    shadowRenderPass_ = VK_NULL_HANDLE;
  }
  if (shadowSampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(device_, shadowSampler_, nullptr);
    shadowSampler_ = VK_NULL_HANDLE;
  }
  for (auto& view : shadowCascadeViews_) {
    if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
    view = VK_NULL_HANDLE;
  }
  if (shadowImageView_ != VK_NULL_HANDLE) {
    vkDestroyImageView(device_, shadowImageView_, nullptr);
    shadowImageView_ = VK_NULL_HANDLE;
  }
  for (auto& view : localSpotShadowViews_) {
    if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
    view = VK_NULL_HANDLE;
  }
  if (localSpotShadowImageView_ != VK_NULL_HANDLE) {
    vkDestroyImageView(device_, localSpotShadowImageView_, nullptr);
    localSpotShadowImageView_ = VK_NULL_HANDLE;
  }
  if (localSpotShadowImage_ != VK_NULL_HANDLE) {
    vkDestroyImage(device_, localSpotShadowImage_, nullptr);
    localSpotShadowImage_ = VK_NULL_HANDLE;
  }
  if (localSpotShadowImageMemory_ != VK_NULL_HANDLE) {
    vkFreeMemory(device_, localSpotShadowImageMemory_, nullptr);
    localSpotShadowImageMemory_ = VK_NULL_HANDLE;
  }
  for (auto& view : localPointShadowViews_) {
    if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
    view = VK_NULL_HANDLE;
  }
  if (localPointShadowImageView_ != VK_NULL_HANDLE) {
    vkDestroyImageView(device_, localPointShadowImageView_, nullptr);
    localPointShadowImageView_ = VK_NULL_HANDLE;
  }
  if (localPointShadowImage_ != VK_NULL_HANDLE) {
    vkDestroyImage(device_, localPointShadowImage_, nullptr);
    localPointShadowImage_ = VK_NULL_HANDLE;
  }
  if (localPointShadowImageMemory_ != VK_NULL_HANDLE) {
    vkFreeMemory(device_, localPointShadowImageMemory_, nullptr);
    localPointShadowImageMemory_ = VK_NULL_HANDLE;
  }
  if (shadowImage_ != VK_NULL_HANDLE) {
    vkDestroyImage(device_, shadowImage_, nullptr);
    shadowImage_ = VK_NULL_HANDLE;
  }
  if (shadowImageMemory_ != VK_NULL_HANDLE) {
    vkFreeMemory(device_, shadowImageMemory_, nullptr);
    shadowImageMemory_ = VK_NULL_HANDLE;
  }
}

void VulkanContext::cleanupSwapchain() {
  for (const auto framebuffer : sceneFramebuffers_)
    if (framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, framebuffer, nullptr);
  sceneFramebuffers_.clear();
  for (const auto framebuffer : swapchainFramebuffers_)
    if (framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, framebuffer, nullptr);
  swapchainFramebuffers_.clear();

  if (skyPipeline_ != VK_NULL_HANDLE) { vkDestroyPipeline(device_, skyPipeline_, nullptr); skyPipeline_ = VK_NULL_HANDLE; }
  if (skyPipelineLayout_ != VK_NULL_HANDLE) { vkDestroyPipelineLayout(device_, skyPipelineLayout_, nullptr); skyPipelineLayout_ = VK_NULL_HANDLE; }
  if (graphicsPipeline_ != VK_NULL_HANDLE) { vkDestroyPipeline(device_, graphicsPipeline_, nullptr); graphicsPipeline_ = VK_NULL_HANDLE; }
  if (pipelineLayout_ != VK_NULL_HANDLE) { vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr); pipelineLayout_ = VK_NULL_HANDLE; }
  if (toneMapPipeline_ != VK_NULL_HANDLE) { vkDestroyPipeline(device_, toneMapPipeline_, nullptr); toneMapPipeline_ = VK_NULL_HANDLE; }
  if (toneMapPipelineLayout_ != VK_NULL_HANDLE) { vkDestroyPipelineLayout(device_, toneMapPipelineLayout_, nullptr); toneMapPipelineLayout_ = VK_NULL_HANDLE; }

  // Descriptor pools are destroyed before the images they reference. Screen-space
  // descriptors also point at the shared G-buffer, depth and environment resources.
  if (toneMapDescriptorPool_ != VK_NULL_HANDLE) {
    vkDestroyDescriptorPool(device_, toneMapDescriptorPool_, nullptr);
    toneMapDescriptorPool_ = VK_NULL_HANDLE;
  }
  toneMapDescriptorSets_.clear();
  if (toneMapDescriptorSetLayout_ != VK_NULL_HANDLE) {
    vkDestroyDescriptorSetLayout(device_, toneMapDescriptorSetLayout_, nullptr);
    toneMapDescriptorSetLayout_ = VK_NULL_HANDLE;
  }
  cleanupScreenSpaceResources();
  cleanupDepthResources();
  cleanupHdrResources();

  if (sceneRenderPass_ != VK_NULL_HANDLE) { vkDestroyRenderPass(device_, sceneRenderPass_, nullptr); sceneRenderPass_ = VK_NULL_HANDLE; }
  if (renderPass_ != VK_NULL_HANDLE) { vkDestroyRenderPass(device_, renderPass_, nullptr); renderPass_ = VK_NULL_HANDLE; }
  for (const auto view : swapchainImageViews_) if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
  swapchainImageViews_.clear();
  swapchainImages_.clear();
  if (swapchain_ != VK_NULL_HANDLE) { vkDestroySwapchainKHR(device_, swapchain_, nullptr); swapchain_ = VK_NULL_HANDLE; }
}

bool VulkanContext::createImGuiDescriptorPool() {
  const std::array<VkDescriptorPoolSize, 11> sizes{{
    {VK_DESCRIPTOR_TYPE_SAMPLER, 1000}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1000},
    {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1000}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1000},
    {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1000}, {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1000},
    {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1000}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1000},
    {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1000}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1000},
    {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1000}
  }};
  VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  info.maxSets = 11000;
  info.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
  info.pPoolSizes = sizes.data();
  return checkVk(vkCreateDescriptorPool(device_, &info, nullptr, &imguiDescriptorPool_),
                 "vkCreateDescriptorPool(ImGui)");
}
bool VulkanContext::initializeImGuiRenderer() {
  if (imguiVulkanInitialized_) return true;
  ImGui_ImplVulkan_InitInfo info{};
  info.Instance = instance_; info.PhysicalDevice = physicalDevice_; info.Device = device_;
  info.QueueFamily = graphicsFamily_; info.Queue = graphicsQueue_;
  info.DescriptorPool = imguiDescriptorPool_; info.RenderPass = renderPass_;
  info.MinImageCount = std::max(2U, static_cast<std::uint32_t>(swapchainImages_.size()) - 1U);
  info.ImageCount = std::max(info.MinImageCount, static_cast<std::uint32_t>(swapchainImages_.size()));
  info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
  if (!ImGui_ImplVulkan_Init(&info)) {
    std::cerr << "Dear ImGui Vulkan backend initialization failed.\n"; return false;
  }
  imguiVulkanInitialized_ = true; return true;
}
void VulkanContext::shutdownImGuiRenderer() {
  if (imguiVulkanInitialized_) { ImGui_ImplVulkan_Shutdown(); imguiVulkanInitialized_ = false; }
}
bool VulkanContext::initializeEditorUi(GLFWwindow* window) {
  IMGUI_CHECKVERSION(); ImGui::CreateContext(); imguiContextInitialized_ = true;
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  if (!ImGui_ImplGlfw_InitForVulkan(window, true)) {
    std::cerr << "Dear ImGui GLFW backend initialization failed.\n"; return false;
  }
  imguiGlfwInitialized_ = true; return initializeImGuiRenderer();
}
void VulkanContext::beginEditorFrame() {
  if (!imguiContextInitialized_ || !imguiGlfwInitialized_ || !imguiVulkanInitialized_) return;
  ImGui_ImplVulkan_NewFrame(); ImGui_ImplGlfw_NewFrame(); ImGui::NewFrame();
}
void VulkanContext::shutdownEditorUi() {
  shutdownImGuiRenderer();
  if (imguiGlfwInitialized_) { ImGui_ImplGlfw_Shutdown(); imguiGlfwInitialized_ = false; }
  if (imguiContextInitialized_) { ImGui::DestroyContext(); imguiContextInitialized_ = false; }
}
void VulkanContext::waitIdle() const {
  if (device_ != VK_NULL_HANDLE) vkDeviceWaitIdle(device_);
}

void VulkanContext::shutdown() {
  if (device_ != VK_NULL_HANDLE) {
    vkDeviceWaitIdle(device_);
    shutdownEditorUi();
    destroyImportedMeshBuffers();
    destroyAllDrawUniformResources();
    cleanupSwapchain();
    destroyMaterialTextures();
    destroyIblTextures();
    cleanupShadowResources();

    if (vertexBuffer_ != VK_NULL_HANDLE) vkDestroyBuffer(device_, vertexBuffer_, nullptr);
    if (vertexBufferMemory_ != VK_NULL_HANDLE) vkFreeMemory(device_, vertexBufferMemory_, nullptr);
    if (indexBuffer_ != VK_NULL_HANDLE) vkDestroyBuffer(device_, indexBuffer_, nullptr);
    if (indexBufferMemory_ != VK_NULL_HANDLE) vkFreeMemory(device_, indexBufferMemory_, nullptr);
    vertexBuffer_ = VK_NULL_HANDLE;
    vertexBufferMemory_ = VK_NULL_HANDLE;
    indexBuffer_ = VK_NULL_HANDLE;
    indexBufferMemory_ = VK_NULL_HANDLE;

    for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
      if (imageAvailableSemaphores_[i] != VK_NULL_HANDLE)
        vkDestroySemaphore(device_, imageAvailableSemaphores_[i], nullptr);
      if (renderFinishedSemaphores_[i] != VK_NULL_HANDLE)
        vkDestroySemaphore(device_, renderFinishedSemaphores_[i], nullptr);
      if (inFlightFences_[i] != VK_NULL_HANDLE)
        vkDestroyFence(device_, inFlightFences_[i], nullptr);
      imageAvailableSemaphores_[i] = VK_NULL_HANDLE;
      renderFinishedSemaphores_[i] = VK_NULL_HANDLE;
      inFlightFences_[i] = VK_NULL_HANDLE;
    }

    if (commandPool_ != VK_NULL_HANDLE) {
      vkDestroyCommandPool(device_, commandPool_, nullptr);
      commandPool_ = VK_NULL_HANDLE;
    }
    if (imguiDescriptorPool_ != VK_NULL_HANDLE) {
      vkDestroyDescriptorPool(device_, imguiDescriptorPool_, nullptr);
      imguiDescriptorPool_ = VK_NULL_HANDLE;
    }
    if (drawDescriptorPool_ != VK_NULL_HANDLE) {
      vkDestroyDescriptorPool(device_, drawDescriptorPool_, nullptr);
      drawDescriptorPool_ = VK_NULL_HANDLE;
    }
    if (drawDescriptorSetLayout_ != VK_NULL_HANDLE) {
      vkDestroyDescriptorSetLayout(device_, drawDescriptorSetLayout_, nullptr);
      drawDescriptorSetLayout_ = VK_NULL_HANDLE;
    }
    vkDestroyDevice(device_, nullptr);
    device_ = VK_NULL_HANDLE;
  }

  if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
    vkDestroySurfaceKHR(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
  }
  if (instance_ != VK_NULL_HANDLE) {
    vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
  }

  physicalDevice_ = VK_NULL_HANDLE;
  graphicsQueue_ = VK_NULL_HANDLE;
  presentQueue_ = VK_NULL_HANDLE;
  initialized_ = false;
  currentFrame_ = 0;
  indexCount_ = 0;
  deviceName_ = "Not selected";
}

} // namespace rage
