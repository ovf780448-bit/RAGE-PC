cmake_minimum_required(VERSION 3.24)
project(RAGEEngine VERSION 0.26.0 LANGUAGES C CXX)
include(CTest)
option(RAGE_BUILD_EDITOR "Build the RAGE desktop editor" ON)
option(RAGE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT WIN32)
 message(FATAL_ERROR "RAGE PC Edition currently targets Windows 10/11 x64.")
endif()
find_package(Vulkan 1.2 REQUIRED)
find_program(GLSLC_EXECUTABLE NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin" REQUIRED)
include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

# Broad, production-oriented model import. USD and VRML are opt-in upstream;
# enable them explicitly so .usd/.usdz and .wrl/.x3dv are included in RAGE.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT ON CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ALL_EXPORTERS_BY_DEFAULT OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_USD_IMPORTER ON CACHE BOOL "" FORCE)
# Assimp 6.0.6's optional VRML path pulls an external MeshLab clone and patch.
# X3D remains enabled as an independent importer; VRML97 ASCII is parsed by RAGE.
set(ASSIMP_BUILD_VRML_IMPORTER OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_X3D_IMPORTER ON CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_USD_VERBOSE_LOGS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "" FORCE)
set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(assimp
 GIT_REPOSITORY https://github.com/assimp/assimp.git
 GIT_TAG v6.0.6
 GIT_SHALLOW TRUE)
FetchContent_Declare(lua
 GIT_REPOSITORY https://github.com/lua/lua.git
 GIT_TAG v5.4.7
 GIT_SHALLOW TRUE)
FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git GIT_TAG 3.4 GIT_SHALLOW TRUE)
FetchContent_Declare(glm GIT_REPOSITORY https://github.com/g-truc/glm.git GIT_TAG 1.0.1 GIT_SHALLOW TRUE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.90.9-docking GIT_SHALLOW TRUE)
FetchContent_Declare(nlohmann_json GIT_REPOSITORY https://github.com/nlohmann/json.git GIT_TAG v3.11.3 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(glfw glm nlohmann_json assimp)
FetchContent_GetProperties(lua)
if(NOT lua_POPULATED)
 FetchContent_Populate(lua)
endif()

# Lua 5.4 is built as a small static runtime for sandboxed per-entity scripts.
add_library(rage_lua STATIC
 ${lua_SOURCE_DIR}/lapi.c ${lua_SOURCE_DIR}/lauxlib.c ${lua_SOURCE_DIR}/lbaselib.c
 ${lua_SOURCE_DIR}/lcode.c ${lua_SOURCE_DIR}/lcorolib.c ${lua_SOURCE_DIR}/lctype.c
 ${lua_SOURCE_DIR}/ldblib.c ${lua_SOURCE_DIR}/ldebug.c ${lua_SOURCE_DIR}/ldo.c
 ${lua_SOURCE_DIR}/ldump.c ${lua_SOURCE_DIR}/lfunc.c ${lua_SOURCE_DIR}/lgc.c
 ${lua_SOURCE_DIR}/linit.c ${lua_SOURCE_DIR}/liolib.c ${lua_SOURCE_DIR}/llex.c
 ${lua_SOURCE_DIR}/lmathlib.c ${lua_SOURCE_DIR}/lmem.c ${lua_SOURCE_DIR}/loadlib.c
 ${lua_SOURCE_DIR}/lobject.c ${lua_SOURCE_DIR}/lopcodes.c ${lua_SOURCE_DIR}/loslib.c
 ${lua_SOURCE_DIR}/lparser.c ${lua_SOURCE_DIR}/lstate.c ${lua_SOURCE_DIR}/lstring.c
 ${lua_SOURCE_DIR}/lstrlib.c ${lua_SOURCE_DIR}/ltable.c ${lua_SOURCE_DIR}/ltablib.c
 ${lua_SOURCE_DIR}/ltm.c ${lua_SOURCE_DIR}/lundump.c ${lua_SOURCE_DIR}/lutf8lib.c
 ${lua_SOURCE_DIR}/lvm.c ${lua_SOURCE_DIR}/lzio.c)
target_include_directories(rage_lua PUBLIC ${lua_SOURCE_DIR})
set_target_properties(rage_lua PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)

FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
 FetchContent_Populate(imgui)
endif()
add_library(rage_imgui STATIC
 "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp"
 "${imgui_SOURCE_DIR}/imgui_tables.cpp" "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
 "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
 "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp")
target_include_directories(rage_imgui PUBLIC "${imgui_SOURCE_DIR}")
target_link_libraries(rage_imgui PUBLIC glfw Vulkan::Vulkan)
set(RAGE_SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${RAGE_SHADER_OUTPUT_DIR}")
set(RAGE_VERTEX_SPV "${RAGE_SHADER_OUTPUT_DIR}/basic.vert.spv")
set(RAGE_FRAGMENT_SPV "${RAGE_SHADER_OUTPUT_DIR}/basic.frag.spv")
set(RAGE_TONEMAP_VERTEX_SPV "${RAGE_SHADER_OUTPUT_DIR}/tonemap.vert.spv")
set(RAGE_TONEMAP_FRAGMENT_SPV "${RAGE_SHADER_OUTPUT_DIR}/tonemap.frag.spv")
set(RAGE_SHADOW_VERTEX_SPV "${RAGE_SHADER_OUTPUT_DIR}/shadow.vert.spv")
set(RAGE_POINT_SHADOW_VERTEX_SPV "${RAGE_SHADER_OUTPUT_DIR}/point_shadow.vert.spv")
set(RAGE_POINT_SHADOW_FRAGMENT_SPV "${RAGE_SHADER_OUTPUT_DIR}/point_shadow.frag.spv")
set(RAGE_SKY_VERTEX_SPV "${RAGE_SHADER_OUTPUT_DIR}/sky.vert.spv")
set(RAGE_SKY_FRAGMENT_SPV "${RAGE_SHADER_OUTPUT_DIR}/sky.frag.spv")
set(RAGE_SSR_FRAGMENT_SPV "${RAGE_SHADER_OUTPUT_DIR}/ssr.frag.spv")
set(RAGE_SSGI_FRAGMENT_SPV "${RAGE_SHADER_OUTPUT_DIR}/ssgi.frag.spv")
set(RAGE_DEPTH_PYRAMID_FRAGMENT_SPV "${RAGE_SHADER_OUTPUT_DIR}/depth_pyramid.frag.spv")
add_custom_command(OUTPUT "${RAGE_VERTEX_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=vert "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.vert" -o "${RAGE_VERTEX_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.vert" VERBATIM)
add_custom_command(OUTPUT "${RAGE_FRAGMENT_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=frag "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.frag" -o "${RAGE_FRAGMENT_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/basic.frag" VERBATIM)
add_custom_command(OUTPUT "${RAGE_TONEMAP_VERTEX_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=vert "${CMAKE_CURRENT_SOURCE_DIR}/shaders/tonemap.vert" -o "${RAGE_TONEMAP_VERTEX_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/tonemap.vert" VERBATIM)
add_custom_command(OUTPUT "${RAGE_TONEMAP_FRAGMENT_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=frag "${CMAKE_CURRENT_SOURCE_DIR}/shaders/tonemap.frag" -o "${RAGE_TONEMAP_FRAGMENT_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/tonemap.frag" VERBATIM)
add_custom_command(OUTPUT "${RAGE_SHADOW_VERTEX_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=vert "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow.vert" -o "${RAGE_SHADOW_VERTEX_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shadow.vert" VERBATIM)
add_custom_command(OUTPUT "${RAGE_POINT_SHADOW_VERTEX_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=vert "${CMAKE_CURRENT_SOURCE_DIR}/shaders/point_shadow.vert" -o "${RAGE_POINT_SHADOW_VERTEX_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/point_shadow.vert" VERBATIM)
add_custom_command(OUTPUT "${RAGE_POINT_SHADOW_FRAGMENT_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=frag "${CMAKE_CURRENT_SOURCE_DIR}/shaders/point_shadow.frag" -o "${RAGE_POINT_SHADOW_FRAGMENT_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/point_shadow.frag" VERBATIM)
add_custom_command(OUTPUT "${RAGE_SKY_VERTEX_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=vert "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sky.vert" -o "${RAGE_SKY_VERTEX_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sky.vert" VERBATIM)
add_custom_command(OUTPUT "${RAGE_SKY_FRAGMENT_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=frag "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sky.frag" -o "${RAGE_SKY_FRAGMENT_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sky.frag" VERBATIM)
add_custom_command(OUTPUT "${RAGE_SSR_FRAGMENT_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=frag "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ssr.frag" -o "${RAGE_SSR_FRAGMENT_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ssr.frag" VERBATIM)
add_custom_command(OUTPUT "${RAGE_SSGI_FRAGMENT_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=frag "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ssgi.frag" -o "${RAGE_SSGI_FRAGMENT_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ssgi.frag" VERBATIM)
add_custom_command(OUTPUT "${RAGE_DEPTH_PYRAMID_FRAGMENT_SPV}"
 COMMAND "${GLSLC_EXECUTABLE}" -fshader-stage=frag "${CMAKE_CURRENT_SOURCE_DIR}/shaders/depth_pyramid.frag" -o "${RAGE_DEPTH_PYRAMID_FRAGMENT_SPV}"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/depth_pyramid.frag" VERBATIM)
add_custom_target(rage_shaders ALL DEPENDS "${RAGE_VERTEX_SPV}" "${RAGE_FRAGMENT_SPV}"
 "${RAGE_TONEMAP_VERTEX_SPV}" "${RAGE_TONEMAP_FRAGMENT_SPV}" "${RAGE_SHADOW_VERTEX_SPV}"
 "${RAGE_POINT_SHADOW_VERTEX_SPV}" "${RAGE_POINT_SHADOW_FRAGMENT_SPV}"
 "${RAGE_SKY_VERTEX_SPV}" "${RAGE_SKY_FRAGMENT_SPV}"
 "${RAGE_SSR_FRAGMENT_SPV}" "${RAGE_SSGI_FRAGMENT_SPV}" "${RAGE_DEPTH_PYRAMID_FRAGMENT_SPV}")
add_library(rage_core
 src/core/Engine.cpp src/core/Time.cpp src/core/JobSystem.cpp src/core/InputReplay.cpp
 src/editor/EditorLayer.cpp src/platform/Window.cpp src/platform/InputSystem.cpp
 src/resources/ResourceManager.cpp
 src/render/Camera.cpp src/render/RenderGraph.cpp src/render/EnvironmentMap.cpp src/render/PhysicalAtmosphere.cpp src/render/VulkanContext.cpp
 src/scene/Scene.cpp src/scene/PrimitiveMeshes.cpp src/physics/PhysicsWorld.cpp src/animation/Animation.cpp
 src/ai/NavGraph.cpp src/scripting/ScriptSystem.cpp src/audio/AudioSystem.cpp
 src/network/UdpSocket.cpp src/localization/Localization.cpp src/debug/Profiler.cpp
 src/assets/AssetCooker.cpp src/assets/AssetDependencyResolver.cpp src/assets/AssetDatabase.cpp src/assets/AssetFileWatcher.cpp src/assets/AssetProjectManager.cpp src/ui/UiSystem.cpp src/debug/Logger.cpp src/debug/CrashReporter.cpp)
add_dependencies(rage_core rage_shaders)
target_include_directories(rage_core PUBLIC src)
target_link_libraries(rage_core PUBLIC Vulkan::Vulkan glfw glm::glm rage_imgui nlohmann_json::nlohmann_json assimp::assimp rage_lua winmm ws2_32 dbghelp windowscodecs ole32 shell32)
target_compile_definitions(rage_core PUBLIC GLFW_INCLUDE_VULKAN GLM_FORCE_RADIANS GLM_FORCE_DEPTH_ZERO_TO_ONE)
if(MSVC)
 target_compile_options(rage_core PRIVATE /W4 /permissive-)
 if(RAGE_WARNINGS_AS_ERRORS)
  target_compile_options(rage_core PRIVATE /WX)
 endif()
else()
 target_compile_options(rage_core PRIVATE -Wall -Wextra -Wpedantic)
 if(RAGE_WARNINGS_AS_ERRORS)
  target_compile_options(rage_core PRIVATE -Werror)
 endif()
endif()
if(RAGE_BUILD_EDITOR)
 add_executable(RAGEEditor src/main.cpp)
 target_link_libraries(RAGEEditor PRIVATE rage_core comdlg32)
 set_target_properties(RAGEEditor PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:RAGEEditor>")
 add_custom_command(TARGET RAGEEditor POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:RAGEEditor>/shaders"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_VERTEX_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/basic.vert.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_FRAGMENT_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/basic.frag.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_TONEMAP_VERTEX_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/tonemap.vert.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_TONEMAP_FRAGMENT_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/tonemap.frag.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_SHADOW_VERTEX_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/shadow.vert.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_POINT_SHADOW_VERTEX_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/point_shadow.vert.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_POINT_SHADOW_FRAGMENT_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/point_shadow.frag.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_SKY_VERTEX_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/sky.vert.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_SKY_FRAGMENT_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/sky.frag.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_SSR_FRAGMENT_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/ssr.frag.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_SSGI_FRAGMENT_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/ssgi.frag.spv"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${RAGE_DEPTH_PYRAMID_FRAGMENT_SPV}" "$<TARGET_FILE_DIR:RAGEEditor>/shaders/depth_pyramid.frag.spv" VERBATIM)
endif()

if(BUILD_TESTING)
 add_executable(rage_scene_tests tests/SceneHierarchyTests.cpp src/scene/Scene.cpp src/scene/PrimitiveMeshes.cpp)
 target_include_directories(rage_scene_tests PRIVATE src)
 target_link_libraries(rage_scene_tests PRIVATE glm::glm nlohmann_json::nlohmann_json assimp::assimp)
 target_compile_definitions(rage_scene_tests PRIVATE GLM_FORCE_RADIANS GLM_FORCE_DEPTH_ZERO_TO_ONE)
 if(MSVC)
  target_compile_options(rage_scene_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_scene_hierarchy_and_components COMMAND rage_scene_tests)

 add_executable(rage_model_import_tests tests/ModelImporterTests.cpp src/scene/Scene.cpp src/scene/PrimitiveMeshes.cpp)
 target_include_directories(rage_model_import_tests PRIVATE src)
 target_link_libraries(rage_model_import_tests PRIVATE glm::glm nlohmann_json::nlohmann_json assimp::assimp)
 if(MSVC)
  target_compile_options(rage_model_import_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_model_import_formats_and_reload COMMAND rage_model_import_tests)

 add_executable(rage_primitive_mesh_tests tests/PrimitiveMeshesTests.cpp src/scene/PrimitiveMeshes.cpp)
 target_include_directories(rage_primitive_mesh_tests PRIVATE src)
 target_link_libraries(rage_primitive_mesh_tests PRIVATE glm::glm)
 if(MSVC)
  target_compile_options(rage_primitive_mesh_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_primitive_mesh_catalog COMMAND rage_primitive_mesh_tests)

 add_executable(rage_render_graph_tests tests/RenderGraphTests.cpp src/render/RenderGraph.cpp)
 target_include_directories(rage_render_graph_tests PRIVATE src)
 if(MSVC)
  target_compile_options(rage_render_graph_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_render_graph_dependencies COMMAND rage_render_graph_tests)

 add_executable(rage_ibl_tests tests/EnvironmentMapTests.cpp src/render/EnvironmentMap.cpp)
 target_include_directories(rage_ibl_tests PRIVATE src)
 target_link_libraries(rage_ibl_tests PRIVATE glm::glm)
 if(MSVC)
  target_compile_options(rage_ibl_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_environment_ibl COMMAND rage_ibl_tests)

 add_executable(rage_atmosphere_tests tests/PhysicalAtmosphereTests.cpp src/render/PhysicalAtmosphere.cpp)
 target_include_directories(rage_atmosphere_tests PRIVATE src)
 target_link_libraries(rage_atmosphere_tests PRIVATE glm::glm)
 if(MSVC)
  target_compile_options(rage_atmosphere_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_physical_atmosphere COMMAND rage_atmosphere_tests)

 add_executable(rage_screen_space_tests tests/ScreenSpaceSettingsTests.cpp)
 target_include_directories(rage_screen_space_tests PRIVATE src)
 if(MSVC)
  target_compile_options(rage_screen_space_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_screen_space_settings COMMAND rage_screen_space_tests)

 add_executable(rage_camera_tests tests/CameraTests.cpp src/render/Camera.cpp)
 target_include_directories(rage_camera_tests PRIVATE src)
 target_link_libraries(rage_camera_tests PRIVATE glfw glm::glm)
 if(MSVC)
  target_compile_options(rage_camera_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_camera_focus_and_zoom COMMAND rage_camera_tests)

 add_executable(rage_shadow_settings_tests tests/ShadowSettingsTests.cpp)
 target_include_directories(rage_shadow_settings_tests PRIVATE src)
 target_link_libraries(rage_shadow_settings_tests PRIVATE glm::glm)
 if(MSVC)
  target_compile_options(rage_shadow_settings_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_shadow_cascade_settings COMMAND rage_shadow_settings_tests)

 add_executable(rage_point_shadow_cubemap_tests tests/PointShadowCubemapTests.cpp)
 target_include_directories(rage_point_shadow_cubemap_tests PRIVATE src)
 target_link_libraries(rage_point_shadow_cubemap_tests PRIVATE glm::glm)
 if(MSVC)
  target_compile_options(rage_point_shadow_cubemap_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_point_shadow_cubemap_seam_stability COMMAND rage_point_shadow_cubemap_tests)

 add_executable(rage_ui_canvas_tests tests/UiCanvasTests.cpp src/ui/UiSystem.cpp)
 target_include_directories(rage_ui_canvas_tests PRIVATE src)
 target_link_libraries(rage_ui_canvas_tests PRIVATE glm::glm nlohmann_json::nlohmann_json)
 if(MSVC)
  target_compile_options(rage_ui_canvas_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_ui_canvas_layout_and_persistence COMMAND rage_ui_canvas_tests)

 add_executable(rage_sky_settings_tests tests/SkySettingsTests.cpp)
 target_include_directories(rage_sky_settings_tests PRIVATE src)
 target_link_libraries(rage_sky_settings_tests PRIVATE glm::glm)
 if(MSVC)
  target_compile_options(rage_sky_settings_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_sky_palette_time_and_transitions COMMAND rage_sky_settings_tests)

 add_executable(rage_cloud_settings_tests tests/CloudSettingsTests.cpp)
 target_include_directories(rage_cloud_settings_tests PRIVATE src)
 target_link_libraries(rage_cloud_settings_tests PRIVATE glm::glm)
 if(MSVC)
  target_compile_options(rage_cloud_settings_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_volumetric_cloud_settings COMMAND rage_cloud_settings_tests)

 add_executable(rage_cloud_noise_tests tests/CloudNoiseDataTests.cpp)
 target_include_directories(rage_cloud_noise_tests PRIVATE src)
 if(MSVC)
  target_compile_options(rage_cloud_noise_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_cloud_noise_asset_validation COMMAND rage_cloud_noise_tests)

 add_executable(rage_script_runtime_tests
  tests/ScriptRuntimeTests.cpp
  src/scripting/ScriptSystem.cpp src/platform/InputSystem.cpp
  src/scene/Scene.cpp src/scene/PrimitiveMeshes.cpp)
 target_include_directories(rage_script_runtime_tests PRIVATE src)
 target_link_libraries(rage_script_runtime_tests PRIVATE glm::glm glfw nlohmann_json::nlohmann_json assimp::assimp rage_lua)
 if(MSVC)
  target_compile_options(rage_script_runtime_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_lua_entity_script_runtime COMMAND rage_script_runtime_tests)

 add_executable(rage_foundation_tests
  tests/EngineFoundationTests.cpp
  src/core/Time.cpp src/core/JobSystem.cpp src/core/InputReplay.cpp
  src/debug/Profiler.cpp src/localization/Localization.cpp
  src/physics/PhysicsWorld.cpp src/animation/Animation.cpp
  src/ai/NavGraph.cpp src/scripting/ScriptSystem.cpp src/platform/InputSystem.cpp
  src/resources/ResourceManager.cpp src/assets/AssetCooker.cpp src/ui/UiSystem.cpp)
 target_include_directories(rage_foundation_tests PRIVATE src)
 target_sources(rage_foundation_tests PRIVATE src/scene/Scene.cpp src/scene/PrimitiveMeshes.cpp)
 target_link_libraries(rage_foundation_tests PRIVATE glm::glm glfw nlohmann_json::nlohmann_json assimp::assimp rage_lua)
 if(MSVC)
  target_compile_options(rage_foundation_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_engine_foundation COMMAND rage_foundation_tests)

 add_executable(rage_logger_tests tests/LoggerTests.cpp src/debug/Logger.cpp)
 target_include_directories(rage_logger_tests PRIVATE src)
 if(MSVC)
  target_compile_options(rage_logger_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_thread_safe_diagnostic_logger COMMAND rage_logger_tests)

 add_executable(rage_asset_dependency_tests
  tests/AssetDependencyResolverTests.cpp
  src/assets/AssetDependencyResolver.cpp
  src/assets/AssetCooker.cpp)
 target_include_directories(rage_asset_dependency_tests PRIVATE src)
 target_link_libraries(rage_asset_dependency_tests PRIVATE nlohmann_json::nlohmann_json assimp::assimp)
 if(MSVC)
  target_compile_options(rage_asset_dependency_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_model_asset_dependency_resolution COMMAND rage_asset_dependency_tests)

 add_executable(rage_asset_cooker_tests
  tests/AssetCookerTests.cpp
  src/assets/AssetCooker.cpp)
 target_include_directories(rage_asset_cooker_tests PRIVATE src)
 target_link_libraries(rage_asset_cooker_tests PRIVATE nlohmann_json::nlohmann_json)
 if(MSVC)
  target_compile_options(rage_asset_cooker_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_asset_package_drift_diagnostics COMMAND rage_asset_cooker_tests)

 add_executable(rage_asset_database_tests
  tests/AssetDatabaseTests.cpp
  src/assets/AssetDatabase.cpp
  src/assets/AssetDependencyResolver.cpp
  src/assets/AssetCooker.cpp)
 target_include_directories(rage_asset_database_tests PRIVATE src)
 target_link_libraries(rage_asset_database_tests PRIVATE nlohmann_json::nlohmann_json assimp::assimp)
 if(MSVC)
  target_compile_options(rage_asset_database_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_asset_database_change_tracking COMMAND rage_asset_database_tests)

 add_executable(rage_asset_project_manager_tests
  tests/AssetProjectManagerTests.cpp
  src/assets/AssetProjectManager.cpp
  src/assets/AssetFileWatcher.cpp
  src/assets/AssetDatabase.cpp
  src/assets/AssetDependencyResolver.cpp
  src/assets/AssetCooker.cpp)
 target_include_directories(rage_asset_project_manager_tests PRIVATE src)
 target_link_libraries(rage_asset_project_manager_tests PRIVATE nlohmann_json::nlohmann_json assimp::assimp)
 if(MSVC)
  target_compile_options(rage_asset_project_manager_tests PRIVATE /W4 /permissive-)
 endif()
 add_test(NAME rage_project_asset_watching_and_background_indexing COMMAND rage_asset_project_manager_tests)
endif()
