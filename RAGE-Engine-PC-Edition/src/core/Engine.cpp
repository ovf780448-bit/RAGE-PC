#include "core/Engine.hpp"
#include <iostream>
#include <algorithm>
#include <unordered_set>
#include <limits>


#include <GLFW/glfw3.h>
namespace rage {
Engine::~Engine(){shutdown();}
bool Engine::initialize(){
 if(!window_.create("RAGE Engine | Project Manager",1600,900))return false;
 std::string crashError;
 if(!crashReporter_.install("CrashDumps",&crashError)){
  std::cerr<<"Crash dump reporter unavailable: "<<crashError<<'\n';
 }
 if(!graphics_.initialize(window_.nativeHandle())){
  std::cerr<<"Vulkan renderer initialization failed. Check the Vulkan SDK and GPU driver.\n";return false;}
 if(!editor_.initialize()){std::cerr<<"RAGE editor workspace initialization failed.\n";return false;}
 initialized_=true;
 std::cout<<"RAGE Engine PC workspace initialized. Vulkan device: "<<graphics_.deviceName()<<'\n';
 std::cout<<"Editor: Hierarchy, Inspector, Content Browser and RAGE Scene serialization.\n";
 return true;
}
void Engine::run(){
 if(!initialized_)return;
 clock_.reset();
 while(!window_.shouldClose()){
  window_.pollEvents();
  const float dt=clock_.tick();
  input_.poll(window_.nativeHandle());
  if(input_.keyPressed(GLFW_KEY_F5)){
   if(editor_.isPlaying()){
    resetSimulationState();
    editor_.stopPlayMode(scene_, &audio_);
   }else if(editor_.hasOpenProject()){
    editor_.beginPlayMode(scene_);
   }
  }
  if(input_.keyPressed(GLFW_KEY_ESCAPE)){
   if(editor_.isPlaying()){
    resetSimulationState();
    editor_.stopPlayMode(scene_, &audio_);
   }else{
    glfwSetWindowShouldClose(window_.nativeHandle(),GLFW_TRUE);
   }
  }
  if(editor_.isPlaying()){
  {
   ScopedProfileSample simulationSample(profiler_,"Engine Simulation");
   std::unordered_set<std::uint64_t> activePhysicsEntities;
   for(const auto& entity : scene_.entities()){
    if(!entity.rigidBody) continue;
    activePhysicsEntities.insert(entity.id);
    auto handleIt=physicsBodies_.find(entity.id);
    if(handleIt==physicsBodies_.end()){
     RigidBody3D body;
     body.position=scene_.worldPosition(entity.id);
     body.velocity=entity.rigidBody->velocity;
     body.mass=entity.rigidBody->mass;
     body.radius=entity.rigidBody->radius;
     body.restitution=entity.rigidBody->restitution;
     body.dynamic=entity.rigidBody->dynamic;
     const auto handle=physics_.createSphere(body);
     handleIt=physicsBodies_.emplace(entity.id,handle).first;
    }else if(auto* body=physics_.body(handleIt->second)){
     const glm::vec3 scenePosition=scene_.worldPosition(entity.id);
     if(glm::dot(scenePosition-body->position,scenePosition-body->position)>0.0004F){
      body->position=scenePosition;
     }
     body->mass=std::max(entity.rigidBody->mass,0.001F);
     body->radius=std::max(entity.rigidBody->radius,0.001F);
     body->restitution=std::clamp(entity.rigidBody->restitution,0.0F,1.0F);
     body->dynamic=entity.rigidBody->dynamic;
     body->velocity=entity.rigidBody->velocity;
    }
   }
   for(auto it=physicsBodies_.begin();it!=physicsBodies_.end();){
    if(!activePhysicsEntities.contains(it->first)){
     physics_.destroyBody(it->second);
     it=physicsBodies_.erase(it);
    }else ++it;
   }
   physics_.step(dt);
   for(const auto& [entityId,handle] : physicsBodies_){
    const auto* body=physics_.body(handle);
    Entity* entity=scene_.findEntity(entityId);
    if(!body || !entity || !entity->rigidBody) continue;
    if(entity->parentId==0){
     entity->transform.position=body->position;
    }else{
     const glm::mat4 parentInverse=glm::inverse(scene_.worldMatrix(entity->parentId));
     entity->transform.position=glm::vec3(parentInverse*glm::vec4(body->position,1.0F));
    }
    entity->rigidBody->velocity=body->velocity;
   }
   scripts_.synchronize(scene_, &input_);
   scripts_.update(dt,scene_, &input_);
  }
  }
  graphics_.beginEditorFrame();
  // Update the camera before the editor builds its gizmo and selection overlay.
  // Previously editor.render() projected these helpers with last frame's camera,
  // then drawFrame() moved the camera before drawing the 3D scene. That one-frame
  // mismatch made the yellow bounds and transform handles appear detached.
  const Entity* selected=scene_.findEntity(editor_.selectedEntity());
  glm::vec3 focusPoint{0.0F};
  float focusRadius=1.7320508F;
  if(selected){
   const glm::mat4 world=scene_.worldMatrix(selected->id);
   glm::vec3 boundsMin{-1.0F},boundsMax{1.0F};
   if(selected->meshRenderer&&selected->meshRenderer->geometry){
    boundsMin=selected->meshRenderer->geometry->boundsMin;
    boundsMax=selected->meshRenderer->geometry->boundsMax;
   }
   const glm::vec3 localCenter=(boundsMin+boundsMax)*0.5F;
   const glm::vec3 halfExtent=(boundsMax-boundsMin)*0.5F;
   focusPoint=glm::vec3(world*glm::vec4(localCenter,1.0F));
   const glm::mat3 basis(world);
   const glm::vec3 worldHalfExtent=glm::abs(basis[0])*halfExtent.x+
      glm::abs(basis[1])*halfExtent.y+glm::abs(basis[2])*halfExtent.z;
   focusRadius=std::max(glm::length(worldHalfExtent),0.1F);
  }else{
   // When nothing is selected, base the zoom safety radius on the whole visible
   // scene, not on a fixed unit cube. This prevents the orbit camera from diving
   // into a large floor or imported environment mesh.
   const auto sceneInstances=scene_.renderInstances();
   glm::vec3 sceneMin{std::numeric_limits<float>::max()};
   glm::vec3 sceneMax{std::numeric_limits<float>::lowest()};
   bool hasSceneBounds=false;
   for(const auto& instance:sceneInstances){
    const glm::vec3 localMin=instance.mesh?instance.mesh->boundsMin:glm::vec3(-1.0F);
    const glm::vec3 localMax=instance.mesh?instance.mesh->boundsMax:glm::vec3(1.0F);
    for(int corner=0;corner<8;++corner){
     const glm::vec3 local{
      (corner&1)?localMax.x:localMin.x,
      (corner&2)?localMax.y:localMin.y,
      (corner&4)?localMax.z:localMin.z};
     const glm::vec3 world=glm::vec3(instance.model*glm::vec4(local,1.0F));
     sceneMin=glm::min(sceneMin,world);
     sceneMax=glm::max(sceneMax,world);
     hasSceneBounds=true;
    }
   }
   if(hasSceneBounds){
    focusPoint=(sceneMin+sceneMax)*0.5F;
    focusRadius=std::max(glm::length(sceneMax-sceneMin)*0.5F,0.75F);
   }
  }
  graphics_.updateCamera(window_.nativeHandle(),dt,editor_.viewportInputAllowed(),focusPoint,focusRadius);
  editor_.render(scene_,graphics_.camera(),audio_,scripts_);
  if(editor_.consumePlayRequest()) editor_.beginPlayMode(scene_);
  if(editor_.consumeStopRequest()){
   // Run on_destroy while runtime entities still exist, then discard every
   // transient physics body before restoring the authored scene snapshot.
   resetSimulationState();
   editor_.stopPlayMode(scene_, &audio_);
  }
  const auto instances=scene_.renderInstances();
  if(!graphics_.drawFrame(window_.nativeHandle(),window_.consumeFramebufferResized(),
                          editor_.viewportAspect(),editor_.viewportRect(),instances,
                          editor_.exposureEv(),editor_.shadowSettings(),editor_.screenSpaceSettings(),
                          editor_.cloudSettings(),scene_.skySettings(),
                          static_cast<float>(clock_.elapsedSeconds()))){
   std::cerr<<"The Vulkan frame loop reported a fatal error.\n";break;}

 }
 graphics_.waitIdle();
}
void Engine::resetSimulationState(){
  scripts_.reset();
  for(const auto& [entityId,handle] : physicsBodies_){
   (void)entityId;
   physics_.destroyBody(handle);
  }
  physicsBodies_.clear();
}

void Engine::shutdown(){
  if(editor_.isPlaying()){
   resetSimulationState();
   editor_.stopPlayMode(scene_, &audio_);
  }
  editor_.saveCurrentProject(scene_);
  graphics_.shutdown();
  crashReporter_.uninstall();
  audio_.stop();
  for(const auto& [entityId,handle] : physicsBodies_){ (void)entityId; physics_.destroyBody(handle); }
  physicsBodies_.clear();
  jobs_.waitIdle();
  jobs_.shutdown();
  resources_.clear();
  window_.destroy();
  initialized_=false;
}
} // namespace rage
