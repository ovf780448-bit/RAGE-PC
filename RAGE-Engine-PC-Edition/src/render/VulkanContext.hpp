#pragma once
#include <GLFW/glfw3.h>
#include <vulkan/vulkan.h>
#include "render/Camera.hpp"
#include "render/CloudSettings.hpp"
#include "render/ShadowSettings.hpp"
#include "render/ScreenSpaceSettings.hpp"
#include "render/EnvironmentMap.hpp"
#include "render/MaterialTextureMipmaps.hpp"
#include "scene/Scene.hpp"
#include <array>
#include <cstdint>
#include <chrono>
#include <filesystem>
#include <span>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
namespace rage {
class VulkanContext final {
public:
 VulkanContext()=default;~VulkanContext();
 VulkanContext(const VulkanContext&)=delete;VulkanContext& operator=(const VulkanContext&)=delete;
 bool initialize(GLFWwindow* window);void beginEditorFrame();
 void updateCamera(GLFWwindow* window, float deltaSeconds, bool viewportHovered,
                   const glm::vec3& focusPoint, float focusRadius);
 bool drawFrame(GLFWwindow* window, bool framebufferResized, float viewportAspect,
                const glm::vec4& viewportRect, std::span<const RenderInstance> instances,
                float exposureEv, const render::ShadowSettings& shadowSettings,
                const render::ScreenSpaceSettings& screenSpaceSettings,
                const render::VolumetricCloudSettings& cloudSettings,
                const std::filesystem::path& environmentHdrPath,
                float environmentIntensity,float environmentRotationDegrees,
                render::IblQualityPreset environmentIblQuality,
                float elapsedSeconds);
 void waitIdle()const;void shutdown();
 [[nodiscard]]const std::string& deviceName()const{return deviceName_;}
 [[nodiscard]]const Camera& camera()const{return camera_;}
private:
 static constexpr std::uint32_t kFramesInFlight=2;
 static constexpr std::uint32_t kShadowCascadeCount=4;
 static constexpr std::uint32_t kMaxLocalSpotShadowCount=4;
 static constexpr std::uint32_t kMaxLocalPointShadowCount=2;
 static constexpr std::uint32_t kCubeShadowFaceCount=6;
 bool createInstance();bool selectPhysicalDevice();bool createLogicalDevice();
 struct ImportedMeshBuffers { const MeshGeometry* source{nullptr}; VkBuffer vertex{VK_NULL_HANDLE}; VkDeviceMemory vertexMemory{VK_NULL_HANDLE}; VkBuffer index{VK_NULL_HANDLE}; VkDeviceMemory indexMemory{VK_NULL_HANDLE}; std::uint32_t indexCount{0}; };
 struct DrawUniformResources {
  std::array<VkBuffer,kFramesInFlight> buffers{};
  std::array<VkDeviceMemory,kFramesInFlight> memories{};
  std::array<VkDescriptorSet,kFramesInFlight> descriptorSets{};
 };
 struct ScreenSpaceImageTarget {
  VkImage image{VK_NULL_HANDLE}; VkDeviceMemory memory{VK_NULL_HANDLE};
  VkImageView view{VK_NULL_HANDLE}; VkFramebuffer framebuffer{VK_NULL_HANDLE};
 };
 struct ScreenSpaceFrameResources {
  VkBuffer uniformBuffer{VK_NULL_HANDLE}; VkDeviceMemory uniformMemory{VK_NULL_HANDLE};
  VkDescriptorSet descriptorSet{VK_NULL_HANDLE};
 };
 struct DepthPyramidResources {
  VkImage image{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  VkImageView fullView{VK_NULL_HANDLE};
  std::vector<VkImageView> mipViews;
  std::vector<VkFramebuffer> mipFramebuffers;
  std::vector<VkDescriptorSet> buildDescriptorSets;
 };
 struct TextureResource {
  VkImage image{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  VkImageView view{VK_NULL_HANDLE};
  VkSampler sampler{VK_NULL_HANDLE};
  VkFormat format{VK_FORMAT_UNDEFINED};
 };
 bool ensureImportedMeshBuffers(const RenderInstance& instance);void destroyImportedMeshBuffers();
 bool createDrawDescriptorResources();bool ensureDrawUniformResources(std::uint64_t entityId);
 bool updateDrawUniform(const RenderInstance& instance,std::uint32_t frameIndex);
 bool updateDrawTextureDescriptors(const RenderInstance& instance,std::uint32_t frameIndex);
 bool createDefaultMaterialTextures();
 bool createDefaultIblResources(
   render::IblQualityPreset quality = render::IblQualityPreset::Balanced);
 bool ensureEnvironmentIbl(const std::filesystem::path& requestedPath,
                           render::IblQualityPreset quality);
 bool createIblTexture(const std::vector<glm::vec4>& pixels,std::uint32_t width,
                       std::uint32_t height,std::uint32_t layers,std::uint32_t mipLevels,
                       bool cube,TextureResource& texture);
 void destroyIblTextures();
 bool createTextureFromRgba(std::vector<std::uint8_t> pixels,std::uint32_t width,
                            std::uint32_t height,render::MaterialMipSemantic semantic,
                            TextureResource& texture);
 const TextureResource& resolveMaterialTexture(
   const std::string& path,render::MaterialMipSemantic semantic,
   const TextureResource& fallback);
 void destroyTextureResource(TextureResource& texture);
 void destroyMaterialTextures();
 void destroyDrawUniformResources(std::uint64_t entityId);void destroyAllDrawUniformResources();
 bool createGeometryBuffers();bool createBuffer(VkDeviceSize,VkBufferUsageFlags,VkMemoryPropertyFlags,VkBuffer&,VkDeviceMemory&);
 bool copyBuffer(VkBuffer,VkBuffer,VkDeviceSize);bool createSwapchain(GLFWwindow*);bool createImageViews();
 bool createDepthResources();bool createHdrResources();bool createRenderPass();bool createGraphicsPipeline();bool createFramebuffers();bool createSceneFramebuffers();
 bool createToneMappingResources();bool createToneMappingPipeline();bool createSkyPipeline();
 bool createScreenSpaceResources();bool createScreenSpaceRenderPass();
 bool createScreenSpacePipeline(const std::filesystem::path&, VkPipeline&);
 bool createDepthPyramidResources();
 bool createDepthPyramidPipeline();
 void cleanupDepthPyramidResources();
 bool updateScreenSpaceResources(std::uint32_t imageIndex,const glm::vec4& viewportRect,
                                 const render::ScreenSpaceSettings& settings);
 void cleanupScreenSpaceResources();bool createShadowResources();bool createShadowRenderPass();bool createShadowFramebuffer();bool createShadowPipeline();
 bool refreshShadowDescriptors();
 bool createCommandPool();bool createCommandBuffers();bool createSyncObjects();bool createImGuiDescriptorPool();
 bool initializeImGuiRenderer();void shutdownImGuiRenderer();bool initializeEditorUi(GLFWwindow*);void shutdownEditorUi();
 bool recordCommandBuffer(VkCommandBuffer,std::uint32_t,float viewportAspect,const glm::vec4& viewportRect,std::span<const RenderInstance>,float exposureEv,
                           const render::VolumetricCloudSettings&,float elapsedSeconds);
 bool recreateSwapchain(GLFWwindow*);void cleanupSwapchain();void cleanupDepthResources();void cleanupHdrResources();void cleanupShadowResources();
 bool loadShader(const std::filesystem::path&,std::vector<std::uint32_t>&)const;
 std::uint32_t findMemoryType(std::uint32_t,VkMemoryPropertyFlags)const;VkFormat findDepthFormat()const;VkFormat findHdrFormat()const;
 bool createImageView(VkImage,VkFormat,VkImageAspectFlags,VkImageView&,std::uint32_t mipLevels=1);
 VkInstance instance_{VK_NULL_HANDLE};VkSurfaceKHR surface_{VK_NULL_HANDLE};VkPhysicalDevice physicalDevice_{VK_NULL_HANDLE};
 VkDevice device_{VK_NULL_HANDLE};VkQueue graphicsQueue_{VK_NULL_HANDLE};VkQueue presentQueue_{VK_NULL_HANDLE};
 std::uint32_t graphicsFamily_{0},presentFamily_{0};std::string deviceName_{"Not selected"};
 bool samplerAnisotropyEnabled_{false};float maxSamplerAnisotropy_{1.0F};
 VkSwapchainKHR swapchain_{VK_NULL_HANDLE};VkFormat swapchainImageFormat_{VK_FORMAT_UNDEFINED};bool swapchainIsSrgb_{true};VkExtent2D swapchainExtent_{};
 std::vector<VkImage> swapchainImages_;std::vector<VkImageView> swapchainImageViews_;
 std::vector<VkImage> depthImages_;std::vector<VkDeviceMemory> depthImageMemories_;std::vector<VkImageView> depthImageViews_;
 VkFormat depthFormat_{VK_FORMAT_UNDEFINED};
 std::vector<VkImage> hdrImages_;std::vector<VkDeviceMemory> hdrImageMemories_;std::vector<VkImageView> hdrImageViews_;
 std::vector<VkImage> gbufferNormalImages_,gbufferAlbedoImages_;
 std::vector<VkDeviceMemory> gbufferNormalMemories_,gbufferAlbedoMemories_;
 std::vector<VkImageView> gbufferNormalViews_,gbufferAlbedoViews_;
 VkFormat hdrFormat_{VK_FORMAT_UNDEFINED};VkSampler hdrSampler_{VK_NULL_HANDLE};
 VkRenderPass sceneRenderPass_{VK_NULL_HANDLE};VkRenderPass renderPass_{VK_NULL_HANDLE};
 VkPipelineLayout pipelineLayout_{VK_NULL_HANDLE};VkPipeline graphicsPipeline_{VK_NULL_HANDLE};
 VkPipelineLayout skyPipelineLayout_{VK_NULL_HANDLE};VkPipeline skyPipeline_{VK_NULL_HANDLE};
 std::vector<VkFramebuffer> sceneFramebuffers_;std::vector<VkFramebuffer> swapchainFramebuffers_;
 VkRenderPass screenSpaceRenderPass_{VK_NULL_HANDLE};
 VkDescriptorSetLayout screenSpaceDescriptorSetLayout_{VK_NULL_HANDLE};
 VkDescriptorPool screenSpaceDescriptorPool_{VK_NULL_HANDLE};
 VkPipelineLayout screenSpacePipelineLayout_{VK_NULL_HANDLE};
 VkPipeline ssrPipeline_{VK_NULL_HANDLE},ssgiPipeline_{VK_NULL_HANDLE};
 VkSampler screenSpaceSampler_{VK_NULL_HANDLE},depthSampler_{VK_NULL_HANDLE};
 VkExtent2D screenSpaceExtent_{};
 std::vector<ScreenSpaceImageTarget> ssrTargets_,ssgiTargets_;
 std::vector<ScreenSpaceFrameResources> screenSpaceFrames_;
 VkDescriptorSetLayout depthPyramidDescriptorSetLayout_{VK_NULL_HANDLE};
 VkDescriptorPool depthPyramidDescriptorPool_{VK_NULL_HANDLE};
 VkPipelineLayout depthPyramidPipelineLayout_{VK_NULL_HANDLE};
 VkPipeline depthPyramidPipeline_{VK_NULL_HANDLE};
 VkSampler depthPyramidSampler_{VK_NULL_HANDLE};
 std::uint32_t depthPyramidMipLevels_{0};
 std::vector<DepthPyramidResources> depthPyramids_;
 render::ScreenSpaceSettings screenSpaceSettings_{};
 glm::mat4 previousViewProjection_{1.0F};
 glm::vec4 previousViewportUvTransform_{0.0F, 0.0F, 1.0F, 1.0F};
 std::uint64_t screenSpaceFrameIndex_{0};
 std::uint32_t previousSsgiHistoryImageIndex_{0};
 bool hasSsgiHistory_{false};
 VkDescriptorSetLayout toneMapDescriptorSetLayout_{VK_NULL_HANDLE};VkDescriptorPool toneMapDescriptorPool_{VK_NULL_HANDLE};
 std::vector<VkDescriptorSet> toneMapDescriptorSets_;VkPipelineLayout toneMapPipelineLayout_{VK_NULL_HANDLE};VkPipeline toneMapPipeline_{VK_NULL_HANDLE};
 VkImage shadowImage_{VK_NULL_HANDLE};VkDeviceMemory shadowImageMemory_{VK_NULL_HANDLE};VkImageView shadowImageView_{VK_NULL_HANDLE};
 std::array<VkImageView,kShadowCascadeCount> shadowCascadeViews_{};
 VkSampler shadowSampler_{VK_NULL_HANDLE};VkRenderPass shadowRenderPass_{VK_NULL_HANDLE};
 std::array<VkFramebuffer,kShadowCascadeCount> shadowFramebuffers_{};
 VkPipelineLayout shadowPipelineLayout_{VK_NULL_HANDLE};VkPipeline shadowPipeline_{VK_NULL_HANDLE};
 // Higher-resolution cascades reduce world-space texel size; PCF in basic.frag softens remaining edges.
 VkExtent2D shadowExtent_{4096,4096};
 std::array<glm::mat4,kShadowCascadeCount> shadowViewProjections_{};
 VkImage localSpotShadowImage_{VK_NULL_HANDLE};
 VkDeviceMemory localSpotShadowImageMemory_{VK_NULL_HANDLE};
 VkImageView localSpotShadowImageView_{VK_NULL_HANDLE};
 std::array<VkImageView,kMaxLocalSpotShadowCount> localSpotShadowViews_{};
 std::array<VkFramebuffer,kMaxLocalSpotShadowCount> localSpotShadowFramebuffers_{};
 VkExtent2D localSpotShadowExtent_{1024,1024};
 std::array<glm::mat4,kMaxLocalSpotShadowCount> localSpotShadowViewProjections_{};
 std::array<std::int32_t,kMaxLocalLights> localSpotShadowIndices_{};
 VkImage localPointShadowImage_{VK_NULL_HANDLE};
 VkDeviceMemory localPointShadowImageMemory_{VK_NULL_HANDLE};
 VkImageView localPointShadowImageView_{VK_NULL_HANDLE};
 std::array<VkImageView,kMaxLocalPointShadowCount*kCubeShadowFaceCount> localPointShadowViews_{};
 std::array<VkFramebuffer,kMaxLocalPointShadowCount*kCubeShadowFaceCount> localPointShadowFramebuffers_{};
 VkExtent2D localPointShadowExtent_{512,512};
 std::array<glm::mat4,kMaxLocalPointShadowCount*kCubeShadowFaceCount> localPointShadowViewProjections_{};
 std::array<std::int32_t,kMaxLocalLights> localPointShadowIndices_{};
 glm::vec4 shadowCascadeSplits_{35.0F,100.0F,180.0F,300.0F};
 glm::vec4 shadowCascadeTexelWorldSize_{0.0F};
 render::ShadowSettings shadowSettings_{};
 float environmentIntensity_{1.0F};
 float environmentRotationRadians_{0.0F};
 std::filesystem::path failedEnvironmentPath_{};
 VkBuffer vertexBuffer_{VK_NULL_HANDLE};VkDeviceMemory vertexBufferMemory_{VK_NULL_HANDLE};
 VkBuffer indexBuffer_{VK_NULL_HANDLE};VkDeviceMemory indexBufferMemory_{VK_NULL_HANDLE};
 std::uint32_t indexCount_{0},gridIndexCount_{0},gridFirstIndex_{0},gridVertexOffset_{0};
 std::unordered_map<std::uint64_t, ImportedMeshBuffers> importedMeshBuffers_;
 VkDescriptorSetLayout drawDescriptorSetLayout_{VK_NULL_HANDLE};VkDescriptorPool drawDescriptorPool_{VK_NULL_HANDLE};
 std::unordered_map<std::uint64_t, DrawUniformResources> drawUniformResources_;
 TextureResource defaultWhiteTexture_{},defaultNormalTexture_{};
 TextureResource environmentMap_{},irradianceMap_{},prefilteredEnvironmentMap_{},brdfIntegrationLut_{};
 std::filesystem::file_time_type environmentTimestamp_{};
 std::filesystem::path environmentResolvedPath_{};
 std::filesystem::path lastEnvironmentRequestedPath_{};
 std::chrono::steady_clock::time_point nextEnvironmentFileProbe_{};
 render::IblQualityPreset lastEnvironmentProbeQuality_{render::IblQualityPreset::Balanced};
 render::IblQualityPreset environmentIblQuality_{render::IblQualityPreset::Balanced};
 render::IblQualityPreset resolvedEnvironmentIblQuality_{render::IblQualityPreset::Balanced};
 bool environmentIblQualityValid_{false};
 bool resolvedEnvironmentIblQualityValid_{false};
 bool environmentTimestampValid_{false};
 bool environmentLoaded_{false};
 std::unordered_map<std::string,TextureResource> materialTextureCache_;
 std::unordered_set<std::string> failedMaterialTextures_;
 VkCommandPool commandPool_{VK_NULL_HANDLE};VkDescriptorPool imguiDescriptorPool_{VK_NULL_HANDLE};
 bool imguiContextInitialized_{false},imguiGlfwInitialized_{false},imguiVulkanInitialized_{false};
 std::array<VkCommandBuffer,kFramesInFlight> commandBuffers_{};
 std::array<VkSemaphore,kFramesInFlight> imageAvailableSemaphores_{},renderFinishedSemaphores_{};
 std::array<VkFence,kFramesInFlight> inFlightFences_{};std::uint32_t currentFrame_{0};bool initialized_{false};
 Camera camera_;
};
}
