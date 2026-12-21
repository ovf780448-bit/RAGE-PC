package com.example.engine3d

import android.content.Context
import android.opengl.GLES30
import android.opengl.GLSurfaceView
import android.opengl.Matrix
import com.example.data.AssetImporter
import com.example.model.*
import java.util.concurrent.ConcurrentHashMap
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.*

data class TransformSnapshot(
    val position: Vec3,
    val rotation: Vec3,
    val scale: Vec3
)

private data class CachedModelPart(
    val mesh: GpuMesh,
    val rawMesh: RawMesh,
    val baseColorFactor: FloatArray,
    val metallicFactor: Float,
    val roughnessFactor: Float,
    val embeddedTexId: Int?
)

class RageGlRenderer(
    context: Context,
    private val onSelectObject: (String?) -> Unit,
    private val onTransformObject: (String, TransformSnapshot, Boolean) -> Unit,
    private val onRendererError: (String?) -> Unit
) : GLSurfaceView.Renderer {

    private val appContext = context.applicationContext

    // Live state snapshots pushed from UI thread
    @Volatile var projectSessionId: Long = 0L
    private var activeSessionId: Long = -1L
    @Volatile var objects: List<SceneObject> = emptyList()
    @Volatile var assets: List<ProjectAsset> = emptyList()
    @Volatile var selectedId: String? = null
    @Volatile var tool: TransformTool = TransformTool.SELECT
    @Volatile var showGrid: Boolean = true
    @Volatile var showBuoyancyDebug: Boolean = false
    @Volatile var renderSettings: RenderSettings = RenderSettings()
    @Volatile var playing: Boolean = false
        set(value) {
            if (field != value) {
                field = value
                playTransitionPending = true
            }
        }
    @Volatile var playMoveX: Float = 0f
    @Volatile var playMoveZ: Float = 0f

    // Camera state
    private var camTarget = floatArrayOf(0f, 0f, 0f)
    private var camYaw = 0.66f
    private var camPitch = 0.24f
    private var camDistance = 11.8f
    private val camPos = floatArrayOf(7f, 2.8f, 9f)
    private var savedCamSnapshot: Pair<FloatArray, FloatArray>? = null

    // Runtime Play Mode player
    private var playerPos = floatArrayOf(0f, -0.55f, 4f)
    @Volatile private var playTransitionPending = false

    // Matrices & viewport
    private var viewportW = 1
    private var viewportH = 1
    private val viewMatrix = FloatArray(16)
    private val projMatrix = FloatArray(16)
    private val viewProjMatrix = FloatArray(16)
    private val invViewProjMatrix = FloatArray(16)
    private val prevViewProjMatrix = FloatArray(16)

    // Cascaded Shadow Maps (up to 3 cascades) & Spot Shadow Maps (up to 2)
    private val csmMatrices = Array(3) { FloatArray(16) }
    private val csmTexelWorld = FloatArray(3) { 0.05f }
    private val spotMatrices = Array(2) { FloatArray(16) }
    private var activeCascadeCount = 3
    private var activeCsmSize = 1024
    private var activeSpotShadowCount = 0
    private val activeSpotLightIndices = intArrayOf(-1, -1)
    private var activeSpotSize = 512

    // L1 SH GI & Reflection Probe AABB
    private val sh0 = FloatArray(3)
    private val sh1X = FloatArray(3)
    private val sh1Y = FloatArray(3)
    private val sh1Z = FloatArray(3)
    private val probeCenter = floatArrayOf(0f, 3f, 0f)
    private val probeBoxMin = floatArrayOf(-18f, -2f, -18f)
    private val probeBoxMax = floatArrayOf(18f, 16f, 18f)

    // Programs & GPU geometry
    private var cloudRayProgram: GlProgram? = null
    private var cloudTemporalProgram: GlProgram? = null
    private var cloudCompositeProgram: GlProgram? = null
    private var shadowProgram: GlProgram? = null
    private var depthNormalProgram: GlProgram? = null
    private var gtaoProgram: GlProgram? = null
    private var pbrProgram: GlProgram? = null
    private var ssrCompositeProgram: GlProgram? = null
    private var unlitProgram: GlProgram? = null

    private var csmShadowFbos: Array<ShadowFbo>? = null
    private var spotShadowFbos: Array<ShadowFbo>? = null
    private var dummyShadowFbo: ShadowFbo? = null
    private var depthNormalFbo: DepthNormalFbo? = null
    private var gtaoFbo: ColorFbo? = null
    private var compactHdrFbo: CompactHdrFbo? = null
    private var waterRefractionFbo: CompactHdrFbo? = null
    private var cloudLowResFbo: ColorFbo? = null
    private var cloudHistoryFboA: ColorFbo? = null
    private var cloudHistoryFboB: ColorFbo? = null
    private var fullscreenQuad: FullscreenQuad? = null

    private var cubeMesh: GpuMesh? = null
    private var sphereMesh: GpuMesh? = null
    private var cylinderMesh: GpuMesh? = null
    private var coneMesh: GpuMesh? = null
    private var circleMesh: GpuMesh? = null
    private var torusMesh: GpuMesh? = null
    private var capsuleMesh: GpuMesh? = null
    private var halfCapsuleMesh: GpuMesh? = null
    private var squareMesh: GpuMesh? = null
    private var squareForwardMesh: GpuMesh? = null
    private var planeMesh: GpuMesh? = null
    private var waterMesh: GpuMesh? = null
    private var lightMarkerMesh: GpuMesh? = null
    private var gridLines: GpuLines? = null
    private var axesLines: GpuLines? = null
    private var gizmoAxisLines: Array<GpuLines>? = null
    private var windEffectLines: GpuLines? = null
    private var uiFrameLines: GpuLines? = null

    @Volatile var liveListenerPos: Vec3 = Vec3(0f, 1.5f, 4f)
        private set
    @Volatile var liveListenerForward: Vec3 = Vec3(0f, 0f, -1f)
        private set

    // Nubis cloud textures, procedural cubemap probe & temporal history
    private var cloudBaseTexId = 0
    private var cloudDetailTexId = 0
    private var cloudBlueNoiseTexId = 0
    private var cloudTexturesReady = false
    private val cloudSeed = (Math.random() * 65536.0).toFloat()
    private val nubisSystem = NubisAtmosphereSystem(cloudSeed)
    private val envCubemap = ProceduralEnvCubemap(32)
    private val waterSystem = WaterSimulationSystem()
    val liveBuoyancyInfos: List<BuoyancyDebugInfo>
        get() = waterSystem.liveBuoyancyInfos
    private var hasValidCloudHistory = false
    private var historyIndex = 0
    private var frameCounter = 0

    // Caches
    private val terrainCache = ConcurrentHashMap<String, Pair<String, GpuMesh>>()
    private val textureCache = ConcurrentHashMap<String, Int>()
    private val modelCache = ConcurrentHashMap<String, List<CachedModelPart>>()
    private val worldMatrixCache = HashMap<String, FloatArray>()

    // Timing
    private var startTimeNs = System.nanoTime()
    private var lastFrameNs = System.nanoTime()

    // Gizmo dragging state
    private var activeGizmoAxis = -1 // 0=X, 1=Y, 2=Z
    private var gizmoDragStartParam = 0f
    private var gizmoInitialTransform: TransformSnapshot? = null
    private var gizmoLastTransform: TransformSnapshot? = null
    private var gizmoDragOrigin = floatArrayOf(0f, 0f, 0f)
    private var glDraggingGizmo = false

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        try {
            GLES30.glEnable(GLES30.GL_DEPTH_TEST)
            GLES30.glDepthFunc(GLES30.GL_LEQUAL)
            GLES30.glClearColor(0.082f, 0.114f, 0.137f, 1f)

            cloudRayProgram = GlProgram(RageShaders.QUAD_VERTEX, RageShaders.NUBIS_CLOUD_FRAGMENT)
            cloudTemporalProgram = GlProgram(RageShaders.QUAD_VERTEX, RageShaders.CLOUD_TEMPORAL_FRAGMENT)
            cloudCompositeProgram = GlProgram(RageShaders.QUAD_VERTEX, RageShaders.CLOUD_COMPOSITE_FRAGMENT)
            shadowProgram = GlProgram(RageShaders.SHADOW_VERTEX, RageShaders.SHADOW_FRAGMENT)
            depthNormalProgram = GlProgram(RageShaders.DEPTH_NORMAL_VERTEX, RageShaders.DEPTH_NORMAL_FRAGMENT)
            gtaoProgram = GlProgram(RageShaders.QUAD_VERTEX, RageShaders.GTAO_FRAGMENT)
            pbrProgram = GlProgram(RageShaders.PBR_VERTEX, RageShaders.PBR_FRAGMENT)
            ssrCompositeProgram = GlProgram(RageShaders.QUAD_VERTEX, RageShaders.SSR_COMPOSITE_FRAGMENT)
            unlitProgram = GlProgram(RageShaders.UNLIT_VERTEX, RageShaders.UNLIT_FRAGMENT)

            csmShadowFbos = arrayOf(ShadowFbo(1024), ShadowFbo(1024), ShadowFbo(1024))
            spotShadowFbos = arrayOf(ShadowFbo(512), ShadowFbo(512))
            dummyShadowFbo = ShadowFbo(4)
            depthNormalFbo = DepthNormalFbo(320, 180)
            gtaoFbo = ColorFbo(320, 180)
            compactHdrFbo = CompactHdrFbo(320, 180)
            cloudLowResFbo = ColorFbo(320, 180)
            cloudHistoryFboA = ColorFbo(320, 180)
            cloudHistoryFboB = ColorFbo(320, 180)
            fullscreenQuad = FullscreenQuad()

            cubeMesh = GpuMesh(MeshBuilders.buildCube())
            sphereMesh = GpuMesh(MeshBuilders.buildSphere())
            cylinderMesh = GpuMesh(MeshBuilders.buildCylinder())
            coneMesh = GpuMesh(MeshBuilders.buildCone())
            circleMesh = GpuMesh(MeshBuilders.buildCircle())
            torusMesh = GpuMesh(MeshBuilders.buildTorus())
            capsuleMesh = GpuMesh(MeshBuilders.buildCapsule(0.28f, 0.9f, 16))
            halfCapsuleMesh = GpuMesh(MeshBuilders.buildHalfCapsule())
            squareMesh = GpuMesh(MeshBuilders.buildSquare())
            squareForwardMesh = GpuMesh(MeshBuilders.buildSquareForward())
            planeMesh = GpuMesh(MeshBuilders.buildPlane())
            waterMesh = GpuMesh(MeshBuilders.buildWaterCube(96))
            waterSystem.initGl()
            lightMarkerMesh = GpuMesh(MeshBuilders.buildSphere(0.14f, 16, 12))

            val (gPos, gCol) = MeshBuilders.buildGridLines(15)
            gridLines = GpuLines(gPos, gCol)
            axesLines = GpuLines(
                floatArrayOf(0f, 0f, 0f, 1.5f, 0f, 0f, 0f, 0f, 0f, 0f, 1.5f, 0f, 0f, 0f, 0f, 0f, 0f, 1.5f),
                floatArrayOf(0.95f, 0.35f, 0.35f, 0.95f, 0.35f, 0.35f, 0.45f, 0.92f, 0.45f, 0.45f, 0.92f, 0.45f, 0.38f, 0.65f, 0.98f, 0.38f, 0.65f, 0.98f)
            )
            gizmoAxisLines = arrayOf(
                GpuLines(floatArrayOf(0f, 0f, 0f, 1.6f, 0f, 0f), floatArrayOf(1f, 0.32f, 0.32f, 1f, 0.32f, 0.32f)),
                GpuLines(floatArrayOf(0f, 0f, 0f, 0f, 1.6f, 0f), floatArrayOf(0.55f, 0.95f, 0.42f, 0.55f, 0.95f, 0.42f)),
                GpuLines(floatArrayOf(0f, 0f, 0f, 0f, 0f, 1.6f), floatArrayOf(0.35f, 0.68f, 1f, 0.35f, 0.68f, 1f))
            )
            windEffectLines = GpuLines(
                floatArrayOf(
                    -0.6f, 0.2f, -0.5f, -0.6f, 0.2f, 0.6f,
                    0.0f, 0.0f, -0.7f, 0.0f, 0.0f, 0.7f,
                    0.6f, -0.2f, -0.5f, 0.6f, -0.2f, 0.6f,
                    0.0f, 0.0f, 0.7f, -0.18f, 0.0f, 0.45f,
                    0.0f, 0.0f, 0.7f, 0.18f, 0.0f, 0.45f
                ),
                floatArrayOf(
                    0.58f, 0.92f, 0.85f, 0.58f, 0.92f, 0.85f,
                    0.64f, 0.95f, 0.72f, 0.64f, 0.95f, 0.72f,
                    0.58f, 0.92f, 0.85f, 0.58f, 0.92f, 0.85f,
                    0.64f, 0.95f, 0.72f, 0.64f, 0.95f, 0.72f,
                    0.64f, 0.95f, 0.72f, 0.64f, 0.95f, 0.72f
                )
            )
            uiFrameLines = GpuLines(
                floatArrayOf(
                    -0.5f, -0.5f, 0f,  0.5f, -0.5f, 0f,
                     0.5f, -0.5f, 0f,  0.5f,  0.5f, 0f,
                     0.5f,  0.5f, 0f, -0.5f,  0.5f, 0f,
                    -0.5f,  0.5f, 0f, -0.5f, -0.5f, 0f
                ),
                FloatArray(24) { idx ->
                    when (idx % 3) {
                        0 -> 0.45f
                        1 -> 0.78f
                        else -> 1.0f
                    }
                }
            )

            // Load high-resolution tileable Nubis volumes: 128^3 Perlin-Worley + 64^3 multi-octave Worley.
            val baseTex = GlTextureUtils.loadVolume3DFromAsset(appContext.assets, "cloudNoiseBase.bin", 128)
            val detailTex = GlTextureUtils.loadVolume3DFromAsset(appContext.assets, "cloudNoiseDetail.bin", 64)
            val blueTex = GlTextureUtils.loadBlueNoiseFromAsset(appContext.assets, "cloudBlueNoise64.bin", 64)
            if (baseTex != null && detailTex != null && blueTex != null) {
                cloudBaseTexId = baseTex
                cloudDetailTexId = detailTex
                cloudBlueNoiseTexId = blueTex
                cloudTexturesReady = true
            }
            onRendererError(null)
        } catch (t: Throwable) {
            onRendererError("Erro ao compilar shader OpenGL ES 3.0: ${t.message}")
        }
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        viewportW = width.coerceAtLeast(1)
        viewportH = height.coerceAtLeast(1)
        hasValidCloudHistory = false
        GLES30.glViewport(0, 0, viewportW, viewportH)
    }

    fun releaseGlResources() {
        cloudRayProgram?.dispose(); cloudRayProgram = null
        cloudTemporalProgram?.dispose(); cloudTemporalProgram = null
        cloudCompositeProgram?.dispose(); cloudCompositeProgram = null
        shadowProgram?.dispose(); shadowProgram = null
        depthNormalProgram?.dispose(); depthNormalProgram = null
        gtaoProgram?.dispose(); gtaoProgram = null
        pbrProgram?.dispose(); pbrProgram = null
        ssrCompositeProgram?.dispose(); ssrCompositeProgram = null
        unlitProgram?.dispose(); unlitProgram = null

        csmShadowFbos?.forEach { it.dispose() }; csmShadowFbos = null
        spotShadowFbos?.forEach { it.dispose() }; spotShadowFbos = null
        dummyShadowFbo?.dispose(); dummyShadowFbo = null
        depthNormalFbo?.dispose(); depthNormalFbo = null
        gtaoFbo?.dispose(); gtaoFbo = null
        compactHdrFbo?.dispose(); compactHdrFbo = null
        waterRefractionFbo?.dispose(); waterRefractionFbo = null
        cloudLowResFbo?.dispose(); cloudLowResFbo = null
        cloudHistoryFboA?.dispose(); cloudHistoryFboA = null
        cloudHistoryFboB?.dispose(); cloudHistoryFboB = null
        fullscreenQuad?.dispose(); fullscreenQuad = null

        cubeMesh?.dispose(); cubeMesh = null
        sphereMesh?.dispose(); sphereMesh = null
        cylinderMesh?.dispose(); cylinderMesh = null
        coneMesh?.dispose(); coneMesh = null
        circleMesh?.dispose(); circleMesh = null
        torusMesh?.dispose(); torusMesh = null
        capsuleMesh?.dispose(); capsuleMesh = null
        halfCapsuleMesh?.dispose(); halfCapsuleMesh = null
        squareMesh?.dispose(); squareMesh = null
        squareForwardMesh?.dispose(); squareForwardMesh = null
        planeMesh?.dispose(); planeMesh = null
        waterMesh?.dispose(); waterMesh = null
        waterSystem.dispose()
        lightMarkerMesh?.dispose(); lightMarkerMesh = null

        gridLines?.dispose(); gridLines = null
        axesLines?.dispose(); axesLines = null
        gizmoAxisLines?.forEach { it.dispose() }; gizmoAxisLines = null
        windEffectLines?.dispose(); windEffectLines = null
        uiFrameLines?.dispose(); uiFrameLines = null

        terrainCache.values.forEach { it.second.dispose() }
        terrainCache.clear()
        val deletedTexIds = ArrayList<Int>(textureCache.size + 16)
        deletedTexIds.addAll(textureCache.values)
        textureCache.clear()
        modelCache.values.flatten().forEach { part ->
            part.mesh.dispose()
            part.embeddedTexId?.let { deletedTexIds.add(it) }
        }
        modelCache.clear()
        MeshVolumeSampler.clearModelCache()

        if (cloudBaseTexId != 0) deletedTexIds.add(cloudBaseTexId)
        if (cloudDetailTexId != 0) deletedTexIds.add(cloudDetailTexId)
        if (cloudBlueNoiseTexId != 0) deletedTexIds.add(cloudBlueNoiseTexId)
        if (nubisSystem.weatherMapTexId != 0) deletedTexIds.add(nubisSystem.weatherMapTexId)
        if (nubisSystem.thermodynamicsMapTexId != 0) deletedTexIds.add(nubisSystem.thermodynamicsMapTexId)
        if (nubisSystem.voxelGridTexId != 0) deletedTexIds.add(nubisSystem.voxelGridTexId)
        if (deletedTexIds.isNotEmpty()) {
            val arr = deletedTexIds.distinct().filter { it != 0 }.toIntArray()
            if (arr.isNotEmpty()) GLES30.glDeleteTextures(arr.size, arr, 0)
        }

        cloudBaseTexId = 0
        cloudDetailTexId = 0
        cloudBlueNoiseTexId = 0
        cloudTexturesReady = false
        hasValidCloudHistory = false
        nubisSystem.resetGlState()
        envCubemap.dispose()
    }

    private fun resetSessionCachesForProjectSwitch() {
        terrainCache.values.forEach { it.second.dispose() }
        terrainCache.clear()

        val deletedTexIds = ArrayList<Int>(textureCache.size + 8)
        deletedTexIds.addAll(textureCache.values)
        textureCache.clear()
        modelCache.values.flatten().forEach { part ->
            part.mesh.dispose()
            part.embeddedTexId?.let { deletedTexIds.add(it) }
        }
        modelCache.clear()
        MeshVolumeSampler.clearModelCache()
        if (deletedTexIds.isNotEmpty()) {
            val arr = deletedTexIds.distinct().filter { it != 0 }.toIntArray()
            if (arr.isNotEmpty()) GLES30.glDeleteTextures(arr.size, arr, 0)
        }

        waterSystem.resetSimulationState()
        worldMatrixCache.clear()
        hasValidCloudHistory = false
        camTarget = floatArrayOf(0f, 0f, 0f)
        camYaw = 0.66f
        camPitch = 0.24f
        camDistance = 11.8f
        savedCamSnapshot = null
        playerPos = floatArrayOf(0f, -0.55f, 4f)
        activeGizmoAxis = -1
        gizmoInitialTransform = null
        gizmoLastTransform = null
        glDraggingGizmo = false
    }

    override fun onDrawFrame(gl: GL10?) {
        val currentSess = projectSessionId
        if (activeSessionId != -1L && currentSess != activeSessionId) {
            resetSessionCachesForProjectSwitch()
        }
        activeSessionId = currentSess

        val nowNs = System.nanoTime()
        val delta = ((nowNs - lastFrameNs) / 1_000_000_000.0).toFloat().coerceIn(0f, 0.05f)
        lastFrameNs = nowNs
        val elapsed = ((nowNs - startTimeNs) / 1_000_000_000.0).toFloat()

        val liveObjects = objects
        val liveAssets = assets
        val liveSettings = renderSettings
        val liveSelected = selectedId

        handlePlayModeTransition(delta)
        updateCameraMatrices()
        computeWorldMatrices(liveObjects)
        syncDynamicTerrains(liveObjects)
        val activeGizmoObjectId = if (activeGizmoAxis != -1) liveSelected else null
        waterSystem.stepBuoyancy(
            liveObjects = liveObjects,
            worldMatrices = worldMatrixCache,
            activeGizmoObjectId = activeGizmoObjectId,
            playerPos = playerPos,
            playing = playing,
            delta = delta,
            collectDebug = showBuoyancyDebug,
            resolveModelMeshes = { assetId ->
                getOrLoadModelParts(assetId, liveAssets).map { it.rawMesh }
            }
        )
        waterSystem.stepSimulations(
            liveObjects = liveObjects,
            worldMatrices = worldMatrixCache,
            playerPos = playerPos,
            playing = playing,
            delta = delta,
            elapsed = elapsed,
            viewportW = viewportW,
            viewportH = viewportH,
            quality = liveSettings.quality
        )
        updateLiveListenerPose(liveObjects)

        val envParams = computeAtmosphereParams(liveSettings, liveObjects)
        val (effWindX, effWindZ) = computeEffectiveWind(liveSettings, liveObjects)
        val lightning = nubisSystem.computeStormLightning(liveSettings, elapsed)
        nubisSystem.syncTexturesIfNeeded(liveSettings, envParams.cloudType)
        envCubemap.syncIfNeeded(
            envParams.sunDir, envParams.sunColor, envParams.skyTop,
            envParams.skyHorizon, envParams.hemiGround, envParams.storm
        )
        computeShProbeAndBounds(liveSettings, envParams, liveObjects)

        val localLights = liveObjects.filter {
            it.visible && it.type == ObjectKind.LIGHT && it.lightType != LightType.SUN
        }.take(4)

        // 1. Cascaded Sun Shadow Maps (2-3 cascades, texel-snapped, hardware PCF) + Spot Shadows (High+)
        if (liveSettings.shadows) {
            renderCsmShadowPasses(liveSettings, liveObjects, envParams.sunDir)
            renderSpotShadowPasses(liveSettings, liveObjects, localLights)
        } else {
            activeSpotShadowCount = 0
            activeSpotLightIndices[0] = -1
            activeSpotLightIndices[1] = -1
        }

        // 2. Half-res Depth+Normal Prepass + optional half-res GTAO (Contact Shadows / GTAO / SSR)
        val needSsrPass = liveSettings.ssrEnabled &&
            (liveSettings.quality == RenderQuality.ULTRA || liveSettings.quality == RenderQuality.EXTREME)
        val needGtaoPass = liveSettings.gtaoEnabled &&
            (liveSettings.quality == RenderQuality.HIGH || liveSettings.quality == RenderQuality.ULTRA || liveSettings.quality == RenderQuality.EXTREME)
        val needContactPass = liveSettings.shadows && liveSettings.contactShadows &&
            liveSettings.quality != RenderQuality.PERFORMANCE
        val needDepthNormal = needContactPass || needGtaoPass || needSsrPass

        var depthNormalReady = false
        var gtaoReady = false
        if (needDepthNormal) {
            depthNormalReady = renderDepthNormalPrePass(liveObjects, liveAssets)
            if (depthNormalReady && needGtaoPass) {
                gtaoReady = renderGtaoPass()
            }
        }

        // 3. Adaptive-resolution Nubis volumetric clouds + checkerboard reconstruction + TAA.
        // Higher profiles retain substantially more silhouette detail before temporal resolve.
        val cloudScale = when (liveSettings.quality) {
            RenderQuality.PERFORMANCE -> 0.35f
            RenderQuality.BALANCED -> 0.50f
            RenderQuality.HIGH -> 0.58f
            RenderQuality.ULTRA -> 0.68f
            RenderQuality.EXTREME -> 0.82f
        }
        val cloudW = (viewportW * cloudScale).toInt().coerceAtLeast(64)
        val cloudH = (viewportH * cloudScale).toInt().coerceAtLeast(64)
        val cloudTexId = renderNubisAndTemporalClouds(
            liveSettings, envParams, effWindX, effWindZ, elapsed, lightning, cloudW, cloudH
        )

        // 4. Main render pass: direct to screen OR via compact R11F_G11F_B10F / RGB10_A2 HDR FBO for SSR / Water & Glass Refraction
        val hdrFbo = compactHdrFbo
        val hasVisibleWater = liveObjects.any { it.visible && it.type == ObjectKind.WATER }
        val hasTransmissiveObjects = liveObjects.any {
            it.visible && (it.transmission ?: 0f) > 0.02f && it.type !in setOf(
                ObjectKind.GROUP, ObjectKind.LIGHT, ObjectKind.UI_ELEMENT,
                ObjectKind.EFFECT, ObjectKind.AUDIO_SOURCE, ObjectKind.AUDIO_LISTENER, ObjectKind.WATER
            )
        }
        val useHdrSsrComposite = needSsrPass && depthNormalReady
        val useHdrPass = (useHdrSsrComposite || hasVisibleWater || hasTransmissiveObjects) && hdrFbo != null && ssrCompositeProgram != null
        var renderedIntoHdr = false
        if (useHdrPass && hdrFbo != null) {
            hdrFbo.ensureSize(viewportW, viewportH)
            if (hdrFbo.isComplete) {
                hdrFbo.bind()
                renderedIntoHdr = true
            }
        }
        if (!renderedIntoHdr) {
            GLES30.glBindFramebuffer(GLES30.GL_FRAMEBUFFER, 0)
            GLES30.glViewport(0, 0, viewportW, viewportH)
        }

        GLES30.glDepthMask(true)
        GLES30.glColorMask(true, true, true, true)
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthFunc(GLES30.GL_LEQUAL)
        GLES30.glClearColor(0.082f, 0.114f, 0.137f, 1f)
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT or GLES30.GL_DEPTH_BUFFER_BIT)

        val outputLinearHdr = if (renderedIntoHdr) 1 else 0
        renderSkyAndCloudsComposite(liveSettings, envParams, lightning, cloudTexId, outputLinearHdr)
        renderPbrObjects(
            liveObjects, liveAssets, liveSettings, liveSelected, envParams, localLights,
            effWindX, effWindZ, elapsed, lightning, depthNormalReady && needContactPass, gtaoReady, outputLinearHdr,
            transmissivePass = if (hasTransmissiveObjects) 0 else -1
        )
        // Render submerged underwater bubbles before water refraction capture so Beer-Lambert absorption & surface refraction apply naturally
        waterSystem.renderUnderwaterBubbles(
            viewProjMatrix = viewProjMatrix,
            camPos = camPos,
            sunDir = envParams.sunDir,
            sunColor = envParams.sunColor,
            sunIntensity = envParams.sunIntensity,
            hemiSky = envParams.hemiSky,
            hemiGround = envParams.hemiGround,
            hemiIntensity = envParams.hemiIntensity,
            fogColor = envParams.fogColor,
            fogNear = envParams.fogNear,
            fogFar = envParams.fogFar,
            exposure = liveSettings.exposure,
            outputLinearHdr = outputLinearHdr
        )

        var refrColorTexId = 0
        var refrDepthTexId = 0
        if ((hasVisibleWater || hasTransmissiveObjects) && renderedIntoHdr && hdrFbo != null) {
            val refrFbo = waterRefractionFbo ?: CompactHdrFbo(viewportW, viewportH).also { waterRefractionFbo = it }
            refrFbo.ensureSize(viewportW, viewportH)
            if (refrFbo.isComplete) {
                refrFbo.blitFrom(hdrFbo)
                hdrFbo.bind()
                refrColorTexId = refrFbo.colorTexId
                refrDepthTexId = refrFbo.depthTexId
            }
        }

        if (hasTransmissiveObjects) {
            renderPbrObjects(
                liveObjects, liveAssets, liveSettings, liveSelected, envParams, localLights,
                effWindX, effWindZ, elapsed, lightning, depthNormalReady && needContactPass, gtaoReady, outputLinearHdr,
                transmissivePass = 1,
                refractionColorTexId = refrColorTexId,
                refractionDepthTexId = refrDepthTexId
            )
            if (hasVisibleWater && renderedIntoHdr && hdrFbo != null) {
                val refrFbo = waterRefractionFbo
                if (refrFbo != null && refrFbo.isComplete) {
                    refrFbo.blitFrom(hdrFbo)
                    hdrFbo.bind()
                    refrColorTexId = refrFbo.colorTexId
                    refrDepthTexId = refrFbo.depthTexId
                }
            }
        }

        waterSystem.renderWaterCubes(
            waterMesh = waterMesh,
            liveObjects = liveObjects,
            worldMatrices = worldMatrixCache,
            selectedId = liveSelected,
            playing = playing,
            viewMatrix = viewMatrix,
            viewProjMatrix = viewProjMatrix,
            viewportW = viewportW,
            viewportH = viewportH,
            nearPlane = 0.1f,
            farPlane = 220f,
            refractionColorTexId = refrColorTexId,
            refractionDepthTexId = refrDepthTexId,
            camPos = camPos,
            sunDir = envParams.sunDir,
            sunColor = envParams.sunColor,
            sunIntensity = envParams.sunIntensity,
            hemiSky = envParams.hemiSky,
            hemiGround = envParams.hemiGround,
            hemiIntensity = envParams.hemiIntensity,
            sh0 = sh0,
            sh1X = sh1X,
            sh1Y = sh1Y,
            sh1Z = sh1Z,
            localLights = localLights,
            envCubemapId = envCubemap.texId,
            skyTop = envParams.skyTop,
            skyHorizon = envParams.skyHorizon,
            rayleighScale = liveSettings.atmosphereRayleigh,
            mieScale = liveSettings.atmosphereMie,
            fogColor = envParams.fogColor,
            fogNear = envParams.fogNear,
            fogFar = envParams.fogFar,
            settings = liveSettings,
            elapsed = elapsed,
            outputLinearHdr = outputLinearHdr
        )
        waterSystem.renderFoamParticles(
            liveObjects = liveObjects,
            worldMatrices = worldMatrixCache,
            viewProjMatrix = viewProjMatrix,
            camPos = camPos,
            sunDir = envParams.sunDir,
            sunColor = envParams.sunColor,
            sunIntensity = envParams.sunIntensity,
            hemiSky = envParams.hemiSky,
            hemiGround = envParams.hemiGround,
            hemiIntensity = envParams.hemiIntensity,
            fogColor = envParams.fogColor,
            fogNear = envParams.fogNear,
            fogFar = envParams.fogFar,
            exposure = liveSettings.exposure,
            outputLinearHdr = outputLinearHdr
        )
        waterSystem.renderSplashes(
            viewProjMatrix = viewProjMatrix,
            camPos = camPos,
            sunDir = envParams.sunDir,
            sunColor = envParams.sunColor,
            sunIntensity = envParams.sunIntensity,
            hemiSky = envParams.hemiSky,
            hemiGround = envParams.hemiGround,
            hemiIntensity = envParams.hemiIntensity,
            fogColor = envParams.fogColor,
            fogNear = envParams.fogNear,
            fogFar = envParams.fogFar,
            exposure = liveSettings.exposure,
            outputLinearHdr = outputLinearHdr
        )

        if (!playing && showGrid) {
            renderGridAndAxes()
        }

        if (renderedIntoHdr && hdrFbo != null) {
            hdrFbo.unbind(viewportW, viewportH)
            renderSsrCompositePass(hdrFbo, liveSettings, applySsr = useHdrSsrComposite)
        }

        if (showBuoyancyDebug) {
            waterSystem.renderBuoyancyDebug(unlitProgram, viewProjMatrix)
        }

        if (!playing && liveSelected != null && tool != TransformTool.SELECT) {
            renderTransformGizmo(liveSelected)
        }

        System.arraycopy(viewProjMatrix, 0, prevViewProjMatrix, 0, 16)
        hasValidCloudHistory = true
        historyIndex = 1 - historyIndex
        frameCounter = (frameCounter + 1) and 0xFFFF
    }

    private fun updateLiveListenerPose(liveObjects: List<SceneObject>) {
        val listenerObj = liveObjects.firstOrNull { it.visible && it.type == ObjectKind.AUDIO_LISTENER }
        if (listenerObj != null) {
            val world = worldMatrixCache[listenerObj.id]
            if (world != null) {
                val fwd4 = FloatArray(4)
                Matrix.multiplyMV(fwd4, 0, world, 0, floatArrayOf(0f, 0f, 1f, 0f), 0)
                val f3 = floatArrayOf(fwd4[0], fwd4[1], fwd4[2]).also { Math3D.normalize3(it) }
                liveListenerPos = Vec3(world[12], world[13], world[14])
                liveListenerForward = Vec3(f3[0], f3[1], f3[2])
                return
            }
        }
        val dir = floatArrayOf(camTarget[0] - camPos[0], camTarget[1] - camPos[1], camTarget[2] - camPos[2])
            .also { Math3D.normalize3(it) }
        liveListenerPos = if (playing) Vec3(playerPos[0], playerPos[1] + 1.1f, playerPos[2]) else Vec3(camPos[0], camPos[1], camPos[2])
        liveListenerForward = Vec3(dir[0], dir[1], dir[2])
    }

    private fun handlePlayModeTransition(delta: Float) {
        if (playTransitionPending) {
            playTransitionPending = false
            if (playing) {
                savedCamSnapshot = camPos.copyOf() to camTarget.copyOf()
                playerPos = floatArrayOf(0f, -0.55f, 4f)
            } else {
                savedCamSnapshot?.let { (savedPos, savedTarget) ->
                    camTarget = savedTarget.copyOf()
                    val dx = savedPos[0] - savedTarget[0]
                    val dy = savedPos[1] - savedTarget[1]
                    val dz = savedPos[2] - savedTarget[2]
                    camDistance = sqrt(dx * dx + dy * dy + dz * dz).coerceIn(2f, 80f)
                    camPitch = asin((dy / camDistance).coerceIn(-0.98f, 0.98f))
                    camYaw = atan2(dx, dz)
                    savedCamSnapshot = null
                }
            }
        }

        if (playing) {
            val mx = playMoveX
            val mz = playMoveZ
            val lenSq = mx * mx + mz * mz
            if (lenSq > 0.0001f) {
                val len = sqrt(lenSq)
                playerPos[0] += (mx / len) * 4.5f * delta
                playerPos[2] += (mz / len) * 4.5f * delta
            }
            val desiredTarget = floatArrayOf(playerPos[0], playerPos[1] + 0.85f, playerPos[2])
            val desiredPos = floatArrayOf(playerPos[0], playerPos[1] + 2.6f, playerPos[2] + 5.8f)
            val lerpAlpha = 1f - 0.001f.pow(delta)
            for (i in 0..2) {
                camPos[i] += (desiredPos[i] - camPos[i]) * lerpAlpha
                camTarget[i] += (desiredTarget[i] - camTarget[i]) * lerpAlpha
            }
        }
    }

    private fun updateCameraMatrices() {
        if (!playing) {
            val cosPitch = cos(camPitch)
            camPos[0] = camTarget[0] + camDistance * cosPitch * sin(camYaw)
            camPos[1] = camTarget[1] + camDistance * sin(camPitch)
            camPos[2] = camTarget[2] + camDistance * cosPitch * cos(camYaw)
        }
        Matrix.setLookAtM(
            viewMatrix, 0,
            camPos[0], camPos[1], camPos[2],
            camTarget[0], camTarget[1], camTarget[2],
            0f, 1f, 0f
        )
        val aspect = viewportW.toFloat() / viewportH.coerceAtLeast(1).toFloat()
        Matrix.perspectiveM(projMatrix, 0, 55f, aspect, 0.1f, 220f)
        Matrix.multiplyMM(viewProjMatrix, 0, projMatrix, 0, viewMatrix, 0)
        Matrix.invertM(invViewProjMatrix, 0, viewProjMatrix, 0)
        if (!hasValidCloudHistory) {
            System.arraycopy(viewProjMatrix, 0, prevViewProjMatrix, 0, 16)
        }
    }

    private fun computeEffectiveWind(settings: RenderSettings, liveObjects: List<SceneObject>): Pair<Float, Float> {
        var wx = settings.windX
        var wz = settings.windZ
        for (obj in liveObjects) {
            if (obj.visible && obj.type == ObjectKind.EFFECT && obj.effectKind == EffectKind.WIND_EFFECT) {
                val world = worldMatrixCache[obj.id] ?: continue
                val dir = FloatArray(4)
                Matrix.multiplyMV(dir, 0, world, 0, floatArrayOf(0f, 0f, 1f, 0f), 0)
                val len = sqrt(dir[0] * dir[0] + dir[2] * dir[2]).coerceAtLeast(0.001f)
                val str = (obj.effectStrength ?: 1.5f).coerceIn(0.1f, 5f) * 0.4f
                wx += (dir[0] / len) * str
                wz += (dir[2] / len) * str
            }
        }
        return wx to wz
    }

    private fun computeWorldMatrices(liveObjects: List<SceneObject>) {
        worldMatrixCache.clear()
        val byId = liveObjects.associateBy { it.id }
        val localCache = HashMap<String, FloatArray>(liveObjects.size)
        for (obj in liveObjects) {
            localCache[obj.id] = Math3D.composeMatrix(obj.position, obj.rotation, obj.scale)
        }

        fun resolveWorld(id: String, visited: MutableSet<String>): FloatArray {
            worldMatrixCache[id]?.let { return it }
            val obj = byId[id] ?: return FloatArray(16).apply { Matrix.setIdentityM(this, 0) }
            val local = localCache[id] ?: return FloatArray(16).apply { Matrix.setIdentityM(this, 0) }
            val parentId = obj.parentId
            val world = if (parentId != null && byId[parentId]?.type == ObjectKind.GROUP && visited.add(id)) {
                val pWorld = resolveWorld(parentId, visited)
                FloatArray(16).also { Matrix.multiplyMM(it, 0, pWorld, 0, local, 0) }
            } else {
                local.copyOf()
            }
            worldMatrixCache[id] = world
            return world
        }

        for (obj in liveObjects) {
            resolveWorld(obj.id, HashSet())
        }
    }

    private fun syncDynamicTerrains(liveObjects: List<SceneObject>) {
        val activeIds = HashSet<String>()
        for (obj in liveObjects) {
            if (obj.type != ObjectKind.TERRAIN) continue
            activeIds.add(obj.id)
            val amp = obj.terrainAmplitude ?: 1.35f
            val freq = obj.terrainFrequency ?: 0.28f
            val seed = obj.terrainSeed ?: 7
            val sig = "$amp|$freq|$seed"
            val existing = terrainCache[obj.id]
            if (existing == null || existing.first != sig) {
                existing?.second?.dispose()
                terrainCache[obj.id] = sig to GpuMesh(MeshBuilders.buildTerrain(amp, freq, seed))
            }
        }
        val toRemove = terrainCache.keys.filter { it !in activeIds }
        for (id in toRemove) {
            terrainCache.remove(id)?.second?.dispose()
        }
    }

    private data class AtmosphereParams(
        val sunPos: FloatArray,
        val sunDir: FloatArray,
        val sunColor: FloatArray,
        val sunIntensity: Float,
        val skyTop: FloatArray,
        val skyHorizon: FloatArray,
        val cloudTint: FloatArray,
        val hemiSky: FloatArray,
        val hemiGround: FloatArray,
        val hemiIntensity: Float,
        val ambientIntensity: Float,
        val fogColor: FloatArray,
        val fogNear: Float,
        val fogFar: Float,
        val storm: Float,
        val coverage: Float,
        val density: Float,
        val cloudType: Int,
        val cloudBase: Float,
        val cloudTop: Float
    )

    private fun computeAtmosphereParams(settings: RenderSettings, liveObjects: List<SceneObject>): AtmosphereParams {
        val hour = settings.timeOfDay
        val daylight = max(0f, sin(((hour - 6f) / 12f) * PI.toFloat()))
        val dawn = max(0f, 1f - abs(hour - 6f) / 3f)
        val dusk = max(0f, 1f - abs(hour - 18f) / 3f)
        val dawnDusk = max(0f, 1f - min(abs(hour - 6f), abs(hour - 18f)) / 3f)

        val sunElevation = sin(((hour - 6f) / 12f) * PI.toFloat())
        val sunAzimuth = ((hour - 12f) / 12f) * PI.toFloat() * 0.78f
        val sunHeight = if (settings.environment == EnvironmentPreset.NIGHT) -5f else sunElevation * 24f + 1.5f
        val sunObj = liveObjects.firstOrNull { it.visible && it.type == ObjectKind.LIGHT && it.lightType == LightType.SUN }
        val sunPos = if (sunObj != null) {
            val lw = worldMatrixCache[sunObj.id]
            if (lw != null) {
                val p = floatArrayOf(lw[12], lw[13], lw[14])
                val len = sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2])
                if (len > 0.1f) floatArrayOf(p[0] / len * 28f, p[1] / len * 28f, p[2] / len * 28f)
                else floatArrayOf(cos(sunAzimuth) * 28f, sunHeight, sin(sunAzimuth) * 28f)
            } else {
                floatArrayOf(cos(sunAzimuth) * 28f, sunHeight, sin(sunAzimuth) * 28f)
            }
        } else {
            floatArrayOf(cos(sunAzimuth) * 28f, sunHeight, sin(sunAzimuth) * 28f)
        }
        val sunDir = sunPos.copyOf().also { Math3D.normalize3(it) }

        val weather = settings.weather
        val storm = when (weather) {
            WeatherPreset.STORM -> 1f
            WeatherPreset.OVERCAST -> 0.58f
            WeatherPreset.FOG -> 0.28f
            else -> 0f
        }
        val weatherLighting = when (weather) {
            WeatherPreset.STORM -> 0.44f
            WeatherPreset.OVERCAST -> 0.68f
            WeatherPreset.FOG -> 0.58f
            else -> 1f
        }

        val nightScale = settings.nightAmbience.coerceIn(RenderBounds.NIGHT_AMBIENCE.start, RenderBounds.NIGHT_AMBIENCE.endInclusive)
        val (baseSkyTop, baseSkyHor) = when (settings.environment) {
            EnvironmentPreset.STUDIO -> Math3D.parseHexColor("#536474") to Math3D.parseHexColor("#aab3b9")
            EnvironmentPreset.DAYLIGHT -> Math3D.parseHexColor(if (daylight > 0.05f) "#347ab9" else "#050a16") to
                Math3D.parseHexColor(if (daylight > 0.05f) "#b4d4e4" else "#16243b")
            EnvironmentPreset.SUNSET -> Math3D.parseHexColor("#543e58") to Math3D.parseHexColor("#efa16f")
            EnvironmentPreset.NIGHT -> Math3D.parseHexColor("#03060f") to Math3D.parseHexColor("#0d182b")
        }

        val sunsetTint = Math3D.parseHexColor("#ffad7a")
        var skyTop = Math3D.lerpColor(baseSkyTop, Math3D.parseHexColor("#16253e"), storm * 0.58f)
        var skyHor = Math3D.lerpColor(baseSkyHor, Math3D.parseHexColor("#68717d"), storm * 0.55f)
        if (settings.environment == EnvironmentPreset.DAYLIGHT) {
            skyTop = Math3D.lerpColor(skyTop, sunsetTint, dawnDusk * 0.48f)
            skyHor = Math3D.lerpColor(skyHor, sunsetTint, dawnDusk * 0.48f)
        }

        val baseSunHex = if (settings.environment == EnvironmentPreset.NIGHT) "#91aee8" else "#fff0d6"
        val sunColor = if (sunObj != null) {
            Math3D.parseHexColor(sunObj.color)
        } else {
            Math3D.lerpColor(Math3D.parseHexColor(baseSunHex), sunsetTint, dawnDusk * 0.82f)
        }
        val cloudTint = Math3D.lerpColor(Math3D.parseHexColor("#f5f6f4"), Math3D.parseHexColor("#858d9a"), storm * 0.62f)

        data class EnvPalette(
            val hemiSky: String,
            val hemiGround: String,
            val sunInt: Float,
            val hemiInt: Float,
            val fill: Float,
            val fogNear: Float,
            val fogFar: Float,
            val fogHex: String
        )
        val ep = when (settings.environment) {
            EnvironmentPreset.STUDIO -> EnvPalette("#cbd5df", "#343a40", 2.2f, 1.25f, 0.35f, 30f, 90f, "#20272d")
            EnvironmentPreset.DAYLIGHT -> EnvPalette("#d7eaff", "#465344", 3.1f, 1.65f, 0.18f, 45f, 140f, "#8ba7b8")
            EnvironmentPreset.SUNSET -> EnvPalette("#ffb47c", "#40312f", 2.6f, 0.9f, 0.12f, 35f, 110f, "#75564e")
            EnvironmentPreset.NIGHT -> EnvPalette("#233763", "#090f19", 0.42f * nightScale, 0.22f * nightScale, 0.03f * nightScale, 25f, 85f, "#080d17")
        }

        val sunIntensity = (if (sunObj != null) {
            (sunObj.lightIntensity ?: 3.1f).coerceIn(0f, 10f)
        } else if (settings.environment == EnvironmentPreset.DAYLIGHT) {
            ep.sunInt * (0.04f * nightScale + daylight * 0.96f)
        } else {
            ep.sunInt
        }) * weatherLighting

        val hemiIntensity = (if (settings.environment == EnvironmentPreset.DAYLIGHT) {
            0.08f * nightScale + daylight * 1.62f
        } else {
            ep.hemiInt
        }) * weatherLighting

        val ambientBaseFill = if (settings.environment == EnvironmentPreset.DAYLIGHT && daylight < 0.08f) {
            ep.fill * (0.18f * nightScale + (daylight / 0.08f) * 0.82f)
        } else {
            ep.fill
        }

        val fogNear = when (weather) {
            WeatherPreset.FOG -> 8f
            WeatherPreset.STORM -> 16f
            WeatherPreset.OVERCAST -> ep.fogNear * 0.82f
            else -> ep.fogNear
        }
        val fogFar = when (weather) {
            WeatherPreset.FOG -> 48f
            WeatherPreset.STORM -> 72f
            WeatherPreset.OVERCAST -> ep.fogFar * 0.78f
            else -> ep.fogFar
        }

        val cloudType = when (settings.cloudFormation) {
            CloudFormation.CUMULUS -> 0
            CloudFormation.STRATUS -> 1
            CloudFormation.CIRRUS -> 2
            CloudFormation.CUMULONIMBUS -> 3
            CloudFormation.AUTO -> when (weather) {
                WeatherPreset.STORM -> 3
                WeatherPreset.OVERCAST, WeatherPreset.FOG -> 1
                WeatherPreset.CLEAR -> 2
                WeatherPreset.PARTLY_CLOUDY -> 0
            }
        }
        val (cloudBase, cloudTop) = when {
            weather == WeatherPreset.FOG && settings.cloudFormation == CloudFormation.AUTO -> 5f to 16f
            cloudType == 1 -> 12f to 26f
            cloudType == 2 -> 36f to 58f
            cloudType == 3 -> 10f to 68f
            else -> 14f to 42f
        }

        val fogRgb = if (settings.environment == EnvironmentPreset.DAYLIGHT) {
            Math3D.hslToRgb(0.58f - 0.12f * (dusk + dawn), 0.24f + 0.25f * daylight, 0.18f + 0.36f * daylight)
        } else {
            Math3D.parseHexColor(ep.fogHex)
        }

        return AtmosphereParams(
            sunPos = sunPos,
            sunDir = sunDir,
            sunColor = sunColor,
            sunIntensity = sunIntensity,
            skyTop = skyTop,
            skyHorizon = skyHor,
            cloudTint = cloudTint,
            hemiSky = Math3D.parseHexColor(ep.hemiSky),
            hemiGround = Math3D.parseHexColor(ep.hemiGround),
            hemiIntensity = hemiIntensity,
            ambientIntensity = ambientBaseFill * weatherLighting * 0.35f,
            fogColor = fogRgb,
            fogNear = fogNear,
            fogFar = fogFar,
            storm = storm,
            coverage = if (!settings.clouds) 0f else settings.cloudCoverage,
            density = settings.cloudDensity * if (weather == WeatherPreset.STORM) 1.22f else 1f,
            cloudType = cloudType,
            cloudBase = cloudBase,
            cloudTop = cloudTop
        )
    }

    private fun computeShProbeAndBounds(
        settings: RenderSettings,
        env: AtmosphereParams,
        liveObjects: List<SceneObject>
    ) {
        // 3 baked Time-of-Day L1 SH probes: Night (0h/24h), Golden Hour (6h/18h), Noon (12h)
        val hour = settings.timeOfDay
        val daylight = max(0f, sin(((hour - 6f) / 12f) * PI.toFloat()))
        val golden = max(0f, 1f - min(abs(hour - 6f), abs(hour - 18f)) / 3.2f)

        val nightTop = floatArrayOf(0.04f, 0.07f, 0.14f)
        val nightGround = floatArrayOf(0.02f, 0.025f, 0.04f)
        val noonTop = floatArrayOf(0.32f, 0.48f, 0.72f)
        val noonGround = floatArrayOf(0.18f, 0.21f, 0.16f)
        val duskTop = floatArrayOf(0.28f, 0.22f, 0.34f)
        val duskGround = floatArrayOf(0.19f, 0.14f, 0.11f)

        val isNightEnv = settings.environment == EnvironmentPreset.NIGHT
        val nightScale = settings.nightAmbience.coerceIn(RenderBounds.NIGHT_AMBIENCE.start, RenderBounds.NIGHT_AMBIENCE.endInclusive)
        val nightGiScale = when {
            isNightEnv -> 0.14f * nightScale
            settings.environment == EnvironmentPreset.DAYLIGHT && daylight < 0.12f ->
                (daylight / 0.12f) + (1f - daylight / 0.12f) * 0.18f * nightScale
            else -> 1f
        }

        val topMix = FloatArray(3)
        val gndMix = FloatArray(3)
        for (c in 0..2) {
            val dayNightTop = nightTop[c] + (noonTop[c] - nightTop[c]) * daylight
            val dayNightGnd = nightGround[c] + (noonGround[c] - nightGround[c]) * daylight
            val bakedTop = dayNightTop + (duskTop[c] - dayNightTop) * golden * 0.65f
            val bakedGnd = dayNightGnd + (duskGround[c] - dayNightGnd) * golden * 0.65f
            // Overlay live sky/environment dome on top of baked ToD SH probes
            topMix[c] = bakedTop * 0.45f + env.hemiSky[c] * env.hemiIntensity * 0.36f
            gndMix[c] = bakedGnd * 0.45f + env.hemiGround[c] * env.hemiIntensity * 0.34f
            val sunBounce = env.sunColor[c] * env.sunIntensity * 0.09f
            sh0[c] = ((topMix[c] + gndMix[c]) * 0.52f + sunBounce * 0.45f) * nightGiScale
            sh1Y[c] = ((topMix[c] - gndMix[c]) * 0.48f + env.sunDir[1] * sunBounce) * nightGiScale
            sh1X[c] = (env.sunDir[0] * sunBounce * 0.95f) * nightGiScale
            sh1Z[c] = (env.sunDir[2] * sunBounce * 0.95f) * nightGiScale
        }

        // Fit reflection probe box around visible scene geometry
        var minX = -16f; var minY = -2f; var minZ = -16f
        var maxX = 16f; var maxY = 14f; var maxZ = 16f
        for (obj in liveObjects) {
            if (!obj.visible || obj.type == ObjectKind.GROUP || obj.type == ObjectKind.LIGHT) continue
            val w = worldMatrixCache[obj.id] ?: continue
            val px = w[12]; val py = w[13]; val pz = w[14]
            val sx = obj.scale.x.absoluteValue + 3f
            val sy = obj.scale.y.absoluteValue + 3f
            val sz = obj.scale.z.absoluteValue + 3f
            minX = min(minX, px - sx); maxX = max(maxX, px + sx)
            minY = min(minY, py - sy); maxY = max(maxY, py + sy)
            minZ = min(minZ, pz - sz); maxZ = max(maxZ, pz + sz)
        }
        probeBoxMin[0] = minX; probeBoxMin[1] = minY; probeBoxMin[2] = minZ
        probeBoxMax[0] = maxX; probeBoxMax[1] = maxY; probeBoxMax[2] = maxZ
        probeCenter[0] = (minX + maxX) * 0.5f
        probeCenter[1] = (minY + maxY) * 0.5f
        probeCenter[2] = (minZ + maxZ) * 0.5f
    }

    private fun renderShadowCasters(prog: GlProgram, mvpLoc: Int, lightSpace: FloatArray, liveObjects: List<SceneObject>) {
        val lightMvp = FloatArray(16)
        for (obj in liveObjects) {
            if (!obj.visible || obj.type in setOf(
                    ObjectKind.GROUP, ObjectKind.LIGHT, ObjectKind.UI_ELEMENT,
                    ObjectKind.EFFECT, ObjectKind.AUDIO_SOURCE, ObjectKind.AUDIO_LISTENER, ObjectKind.WATER
                )
            ) continue
            if ((obj.transmission ?: 0f) > 0.45f) continue
            val world = worldMatrixCache[obj.id] ?: continue
            Matrix.multiplyMM(lightMvp, 0, lightSpace, 0, world, 0)
            GLES30.glUniformMatrix4fv(mvpLoc, 1, false, lightMvp, 0)
            drawObjectGeometry(obj)
        }
        if (playing) {
            val playerWorld = Math3D.composeMatrix(Vec3(playerPos[0], playerPos[1] + 0.72f, playerPos[2]), Vec3(), Vec3(1f, 1f, 1f))
            Matrix.multiplyMM(lightMvp, 0, lightSpace, 0, playerWorld, 0)
            GLES30.glUniformMatrix4fv(mvpLoc, 1, false, lightMvp, 0)
            capsuleMesh?.draw()
        }
    }

    private fun renderCsmShadowPasses(settings: RenderSettings, liveObjects: List<SceneObject>, sunDir: FloatArray) {
        val prog = shadowProgram ?: return
        val fbos = csmShadowFbos ?: return

        activeCascadeCount = if (settings.quality == RenderQuality.PERFORMANCE) 2 else 3
        activeCsmSize = when (settings.quality) {
            RenderQuality.PERFORMANCE, RenderQuality.BALANCED -> 1024
            RenderQuality.HIGH -> 1536
            RenderQuality.ULTRA, RenderQuality.EXTREME -> 2048
        }
        val extents = if (activeCascadeCount == 2) {
            floatArrayOf(8.5f, 34f, 64f)
        } else {
            floatArrayOf(7.0f, 22f, 60f)
        }

        val clampedSun = floatArrayOf(sunDir[0], max(sunDir[1], 0.16f), sunDir[2]).also { Math3D.normalize3(it) }
        val up = if (abs(clampedSun[1]) > 0.98f) floatArrayOf(0f, 0f, 1f) else floatArrayOf(0f, 1f, 0f)
        val rotView = FloatArray(16)
        Matrix.setLookAtM(
            rotView, 0,
            0f, 0f, 0f,
            -clampedSun[0], -clampedSun[1], -clampedSun[2],
            up[0], up[1], up[2]
        )
        val invRot = FloatArray(16)
        Matrix.transposeM(invRot, 0, rotView, 0)
        val focusLight = FloatArray(4)
        Matrix.multiplyMV(focusLight, 0, rotView, 0, floatArrayOf(camTarget[0], camTarget[1], camTarget[2], 1f), 0)

        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(true)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        prog.use()
        val mvpLoc = prog.loc("uLightMVP")

        val lightView = FloatArray(16)
        val lightProj = FloatArray(16)
        val snappedWorld = FloatArray(4)

        for (c in 0 until activeCascadeCount) {
            val fbo = fbos[c]
            fbo.ensureSize(activeCsmSize)
            val extent = extents[c]
            val texelWorld = (2f * extent) / activeCsmSize.toFloat()
            csmTexelWorld[c] = texelWorld

            // Texel-grid snapping prevents shadow shimmer during camera movement
            val sx = floor(focusLight[0] / texelWorld) * texelWorld
            val sy = floor(focusLight[1] / texelWorld) * texelWorld
            Matrix.multiplyMV(snappedWorld, 0, invRot, 0, floatArrayOf(sx, sy, focusLight[2], 1f), 0)

            val eyeX = snappedWorld[0] + clampedSun[0] * 75f
            val eyeY = snappedWorld[1] + clampedSun[1] * 75f
            val eyeZ = snappedWorld[2] + clampedSun[2] * 75f
            Matrix.setLookAtM(lightView, 0, eyeX, eyeY, eyeZ, snappedWorld[0], snappedWorld[1], snappedWorld[2], up[0], up[1], up[2])
            Matrix.orthoM(lightProj, 0, -extent, extent, -extent, extent, 1f, 150f)
            Matrix.multiplyMM(csmMatrices[c], 0, lightProj, 0, lightView, 0)

            fbo.bind()
            GLES30.glClear(GLES30.GL_DEPTH_BUFFER_BIT)
            renderShadowCasters(prog, mvpLoc, csmMatrices[c], liveObjects)
        }
        fbos[0].unbind(viewportW, viewportH)
    }

    private fun renderSpotShadowPasses(
        settings: RenderSettings,
        liveObjects: List<SceneObject>,
        localLights: List<SceneObject>
    ) {
        activeSpotShadowCount = 0
        activeSpotLightIndices[0] = -1
        activeSpotLightIndices[1] = -1
        if (settings.quality != RenderQuality.HIGH &&
            settings.quality != RenderQuality.ULTRA &&
            settings.quality != RenderQuality.EXTREME
        ) return

        val prog = shadowProgram ?: return
        val fbos = spotShadowFbos ?: return
        activeSpotSize = if (settings.quality == RenderQuality.HIGH) 512 else 1024

        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(true)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        prog.use()
        val mvpLoc = prog.loc("uLightMVP")
        val spotView = FloatArray(16)
        val spotProj = FloatArray(16)

        for ((idx, light) in localLights.withIndex()) {
            if (activeSpotShadowCount >= 2) break
            if (light.lightType != LightType.SPOT) continue
            val lw = worldMatrixCache[light.id] ?: continue
            val lPos = floatArrayOf(lw[12], lw[13], lw[14])
            val downDir = FloatArray(4)
            Matrix.multiplyMV(downDir, 0, lw, 0, floatArrayOf(0f, -1f, 0f, 0f), 0)
            val d3 = floatArrayOf(downDir[0], downDir[1], downDir[2]).also { Math3D.normalize3(it) }
            val upSpot = if (abs(d3[1]) > 0.98f) floatArrayOf(0f, 0f, 1f) else floatArrayOf(0f, 1f, 0f)
            val fovDeg = ((light.lightAngle ?: 38f) * 2.15f).coerceIn(15f, 150f)
            val far = (light.lightDistance ?: 18f).coerceIn(2f, 120f)

            Matrix.setLookAtM(
                spotView, 0,
                lPos[0], lPos[1], lPos[2],
                lPos[0] + d3[0], lPos[1] + d3[1], lPos[2] + d3[2],
                upSpot[0], upSpot[1], upSpot[2]
            )
            Matrix.perspectiveM(spotProj, 0, fovDeg, 1f, 0.25f, far)
            val slot = activeSpotShadowCount
            Matrix.multiplyMM(spotMatrices[slot], 0, spotProj, 0, spotView, 0)

            val fbo = fbos[slot]
            fbo.ensureSize(activeSpotSize)
            fbo.bind()
            GLES30.glClear(GLES30.GL_DEPTH_BUFFER_BIT)
            renderShadowCasters(prog, mvpLoc, spotMatrices[slot], liveObjects)

            activeSpotLightIndices[slot] = idx
            activeSpotShadowCount++
        }
        if (activeSpotShadowCount > 0) {
            fbos[0].unbind(viewportW, viewportH)
        }
    }

    private fun renderDepthNormalPrePass(
        liveObjects: List<SceneObject>,
        liveAssets: List<ProjectAsset>
    ): Boolean {
        val prog = depthNormalProgram ?: return false
        val fbo = depthNormalFbo ?: return false
        val halfW = (viewportW / 2).coerceAtLeast(64)
        val halfH = (viewportH / 2).coerceAtLeast(64)
        fbo.ensureSize(halfW, halfH)
        if (!fbo.isComplete) return false

        fbo.bind()
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(true)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        GLES30.glDisable(GLES30.GL_BLEND)
        GLES30.glClearColor(0.5f, 0.5f, 1.0f, 0.0f)
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT or GLES30.GL_DEPTH_BUFFER_BIT)

        prog.use()
        GLES30.glUniformMatrix4fv(prog.loc("uViewProj"), 1, false, viewProjMatrix, 0)
        val modelLoc = prog.loc("uModel")
        val glossLoc = prog.loc("uGlossiness")

        for (obj in liveObjects) {
            if (!obj.visible || obj.type in setOf(
                    ObjectKind.GROUP, ObjectKind.LIGHT, ObjectKind.UI_ELEMENT,
                    ObjectKind.EFFECT, ObjectKind.AUDIO_SOURCE, ObjectKind.AUDIO_LISTENER, ObjectKind.WATER
                )
            ) continue
            val world = worldMatrixCache[obj.id] ?: continue
            GLES30.glUniformMatrix4fv(modelLoc, 1, false, world, 0)
            val wetBoost = (obj.wetness ?: 0f).coerceIn(0f, 1f) * 0.72f
            if (obj.type == ObjectKind.MODEL) {
                val parts = getOrLoadModelParts(obj.assetId, liveAssets)
                for (p in parts) {
                    val rough = ((obj.roughness ?: p.roughnessFactor) * (1f - wetBoost)).coerceIn(0.03f, 1f)
                    GLES30.glUniform1f(glossLoc, 1f - rough)
                    p.mesh.draw()
                }
            } else {
                val rough = ((obj.roughness ?: 0.72f) * (1f - wetBoost)).coerceIn(0.03f, 1f)
                GLES30.glUniform1f(glossLoc, 1f - rough)
                drawObjectGeometry(obj)
            }
        }
        if (playing) {
            val playerWorld = Math3D.composeMatrix(Vec3(playerPos[0], playerPos[1] + 0.72f, playerPos[2]), Vec3(), Vec3(1f, 1f, 1f))
            GLES30.glUniformMatrix4fv(modelLoc, 1, false, playerWorld, 0)
            GLES30.glUniform1f(glossLoc, 0.28f)
            capsuleMesh?.draw()
        }

        fbo.unbind(viewportW, viewportH)
        return true
    }

    private fun renderGtaoPass(): Boolean {
        val prog = gtaoProgram ?: return false
        val dnFbo = depthNormalFbo ?: return false
        val aoFbo = gtaoFbo ?: return false
        val quad = fullscreenQuad ?: return false
        aoFbo.ensureSize(dnFbo.width, dnFbo.height)
        if (!aoFbo.isComplete) return false

        aoFbo.bind()
        GLES30.glDisable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(false)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        GLES30.glDisable(GLES30.GL_BLEND)
        GLES30.glClearColor(1f, 1f, 1f, 1f)
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT)

        prog.use()
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, dnFbo.depthTexId)
        GLES30.glUniform1i(prog.loc("uSceneDepthTex"), 0)

        GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, dnFbo.normalTexId)
        GLES30.glUniform1i(prog.loc("uSceneNormalTex"), 1)

        GLES30.glUniformMatrix4fv(prog.loc("uInvViewProj"), 1, false, invViewProjMatrix, 0)
        GLES30.glUniformMatrix4fv(prog.loc("uViewProj"), 1, false, viewProjMatrix, 0)
        GLES30.glUniform3fv(prog.loc("uCameraPos"), 1, camPos, 0)
        GLES30.glUniform2f(prog.loc("uTexelSize"), 1f / dnFbo.width.toFloat(), 1f / dnFbo.height.toFloat())
        quad.draw()

        aoFbo.unbind(viewportW, viewportH)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glDepthMask(true)
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        return true
    }

    private fun renderNubisAndTemporalClouds(
        settings: RenderSettings,
        env: AtmosphereParams,
        windX: Float,
        windZ: Float,
        elapsed: Float,
        lightning: Float,
        cloudW: Int,
        cloudH: Int
    ): Int {
        val rayProg = cloudRayProgram ?: return 0
        val tempProg = cloudTemporalProgram ?: return 0
        val quad = fullscreenQuad ?: return 0
        val lowFbo = cloudLowResFbo ?: return 0
        val histA = cloudHistoryFboA ?: return 0
        val histB = cloudHistoryFboB ?: return 0

        if (lowFbo.width != cloudW || lowFbo.height != cloudH) {
            hasValidCloudHistory = false
        }
        lowFbo.ensureSize(cloudW, cloudH)
        histA.ensureSize(cloudW, cloudH)
        histB.ensureSize(cloudW, cloudH)
        if (!lowFbo.isComplete || !histA.isComplete || !histB.isComplete) {
            return 0
        }

        GLES30.glDisable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(false)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        GLES30.glDisable(GLES30.GL_BLEND)

        // Pass 1: Low-res Checkerboard Nubis Raymarch + Voxel SDF + God Rays
        lowFbo.bind()
        GLES30.glClearColor(0f, 0f, 0f, 0f)
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT)
        rayProg.use()

        GLES30.glUniformMatrix4fv(rayProg.loc("uInvViewProj"), 1, false, invViewProjMatrix, 0)
        GLES30.glUniform3fv(rayProg.loc("uCameraPosition"), 1, camPos, 0)
        GLES30.glUniform3fv(rayProg.loc("uSunDirection"), 1, env.sunDir, 0)
        GLES30.glUniform3fv(rayProg.loc("uSunColor"), 1, env.sunColor, 0)
        GLES30.glUniform3fv(rayProg.loc("uSkyTop"), 1, env.skyTop, 0)
        GLES30.glUniform3fv(rayProg.loc("uSkyHorizon"), 1, env.skyHorizon, 0)
        GLES30.glUniform3fv(rayProg.loc("uCloudTint"), 1, env.cloudTint, 0)
        GLES30.glUniform1f(rayProg.loc("uTime"), elapsed)
        GLES30.glUniform1f(rayProg.loc("uCloudSeed"), cloudSeed)
        GLES30.glUniform1f(rayProg.loc("uCoverage"), env.coverage)
        GLES30.glUniform1f(rayProg.loc("uDensity"), env.density)
        GLES30.glUniform1f(rayProg.loc("uPrecipitation"), settings.precipitation)
        GLES30.glUniform1f(rayProg.loc("uWindX"), windX)
        GLES30.glUniform1f(rayProg.loc("uWindZ"), windZ)
        GLES30.glUniform1f(rayProg.loc("uCloudBase"), env.cloudBase)
        GLES30.glUniform1f(rayProg.loc("uCloudTop"), env.cloudTop)
        GLES30.glUniform1f(rayProg.loc("uStorm"), env.storm)
        GLES30.glUniform1f(rayProg.loc("uStormLightning"), lightning)
        GLES30.glUniform1f(rayProg.loc("uRayleighScale"), settings.atmosphereRayleigh)
        GLES30.glUniform1f(rayProg.loc("uMieScale"), settings.atmosphereMie)
        GLES30.glUniform1f(rayProg.loc("uCloudSilverLining"), settings.cloudSilverLining)
        GLES30.glUniform1f(rayProg.loc("uSunCorona"), settings.sunCorona)
        GLES30.glUniform1f(rayProg.loc("uNightAmbience"), settings.nightAmbience)
        GLES30.glUniform1i(rayProg.loc("uCloudType"), env.cloudType)

        val profileSteps = when (settings.quality) {
            RenderQuality.PERFORMANCE -> 20
            RenderQuality.BALANCED -> 28
            RenderQuality.HIGH -> 36
            RenderQuality.ULTRA -> 46
            RenderQuality.EXTREME -> 58
        }
        val steps = if (settings.cloudSteps > 0) settings.cloudSteps.coerceIn(12, 64) else profileSteps
        val lightSteps = when (settings.quality) {
            RenderQuality.PERFORMANCE -> 1
            RenderQuality.BALANCED -> 2
            RenderQuality.HIGH -> 2
            RenderQuality.ULTRA -> 3
            RenderQuality.EXTREME -> 4
        }
        val checkerboardFlag = if (settings.checkerboardClouds) 1 else 0
        val frameMod = frameCounter % 64
        GLES30.glUniform1i(rayProg.loc("uSteps"), steps)
        GLES30.glUniform1i(rayProg.loc("uLightSteps"), lightSteps)
        GLES30.glUniform1i(rayProg.loc("uGodRaysEnabled"), if (settings.godRays) 1 else 0)
        GLES30.glUniform1i(rayProg.loc("uFrameMod"), frameMod)
        GLES30.glUniform1i(rayProg.loc("uCheckerboard"), checkerboardFlag)
        GLES30.glUniform1f(rayProg.loc("uNoiseReady"), if (cloudTexturesReady) 1f else 0f)
        GLES30.glUniform1f(rayProg.loc("uVoxelReady"), if (nubisSystem.voxelGridTexId != 0) 1f else 0f)

        if (cloudTexturesReady) {
            GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_3D, cloudBaseTexId)
            GLES30.glUniform1i(rayProg.loc("uShapeTexture"), 0)

            GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_3D, cloudDetailTexId)
            GLES30.glUniform1i(rayProg.loc("uDetailTexture"), 1)

            GLES30.glActiveTexture(GLES30.GL_TEXTURE2)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, cloudBlueNoiseTexId)
            GLES30.glUniform1i(rayProg.loc("uBlueNoise"), 2)
        }

        if (nubisSystem.weatherMapTexId != 0) {
            GLES30.glActiveTexture(GLES30.GL_TEXTURE3)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, nubisSystem.weatherMapTexId)
            GLES30.glUniform1i(rayProg.loc("uWeatherMap"), 3)
        }
        if (nubisSystem.voxelGridTexId != 0) {
            GLES30.glActiveTexture(GLES30.GL_TEXTURE4)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_3D, nubisSystem.voxelGridTexId)
            GLES30.glUniform1i(rayProg.loc("uVoxelGrid"), 4)
        }
        if (nubisSystem.thermodynamicsMapTexId != 0) {
            GLES30.glActiveTexture(GLES30.GL_TEXTURE5)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, nubisSystem.thermodynamicsMapTexId)
            GLES30.glUniform1i(rayProg.loc("uThermodynamicsMap"), 5)
        }

        quad.draw()

        // Pass 2: Spatial-Temporal Checkerboard + TAA Reprojection ping-pong
        val writeHist = if (historyIndex == 0) histA else histB
        val readHist = if (historyIndex == 0) histB else histA

        writeHist.bind()
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT)
        tempProg.use()

        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, lowFbo.colorTexId)
        GLES30.glUniform1i(tempProg.loc("uCurrCloudTex"), 0)

        GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, readHist.colorTexId)
        GLES30.glUniform1i(tempProg.loc("uPrevCloudTex"), 1)

        GLES30.glUniformMatrix4fv(tempProg.loc("uInvViewProj"), 1, false, invViewProjMatrix, 0)
        GLES30.glUniformMatrix4fv(tempProg.loc("uPrevViewProj"), 1, false, prevViewProjMatrix, 0)
        GLES30.glUniform3fv(tempProg.loc("uCameraPosition"), 1, camPos, 0)
        GLES30.glUniform2f(tempProg.loc("uTexelSize"), 1f / cloudW.toFloat(), 1f / cloudH.toFloat())
        GLES30.glUniform1f(tempProg.loc("uCloudBase"), env.cloudBase)
        GLES30.glUniform1f(tempProg.loc("uCloudTop"), env.cloudTop)
        GLES30.glUniform1f(tempProg.loc("uHistoryValid"), if (hasValidCloudHistory) 1f else 0f)
        GLES30.glUniform1i(tempProg.loc("uTemporalEnabled"), if (settings.temporalClouds) 1 else 0)
        GLES30.glUniform1i(tempProg.loc("uCheckerboard"), checkerboardFlag)
        GLES30.glUniform1i(tempProg.loc("uFrameMod"), frameMod)

        quad.draw()
        writeHist.unbind(viewportW, viewportH)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glDepthMask(true)
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        return writeHist.colorTexId
    }

    private fun renderSkyAndCloudsComposite(
        settings: RenderSettings,
        env: AtmosphereParams,
        lightning: Float,
        cloudTexId: Int,
        outputLinearHdr: Int
    ) {
        val compProg = cloudCompositeProgram ?: return
        val quad = fullscreenQuad ?: return

        GLES30.glDisable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(false)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        GLES30.glDisable(GLES30.GL_BLEND)

        compProg.use()
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, cloudTexId)
        GLES30.glUniform1i(compProg.loc("uCloudHistoryTex"), 0)
        GLES30.glUniform1i(compProg.loc("uHasCloudTex"), if (cloudTexId != 0) 1 else 0)

        GLES30.glUniformMatrix4fv(compProg.loc("uInvViewProj"), 1, false, invViewProjMatrix, 0)
        GLES30.glUniform3fv(compProg.loc("uCameraPosition"), 1, camPos, 0)
        GLES30.glUniform3fv(compProg.loc("uSunDirection"), 1, env.sunDir, 0)
        GLES30.glUniform3fv(compProg.loc("uSunColor"), 1, env.sunColor, 0)
        GLES30.glUniform3fv(compProg.loc("uSkyTop"), 1, env.skyTop, 0)
        GLES30.glUniform3fv(compProg.loc("uSkyHorizon"), 1, env.skyHorizon, 0)
        GLES30.glUniform1f(compProg.loc("uRayleighScale"), settings.atmosphereRayleigh)
        GLES30.glUniform1f(compProg.loc("uMieScale"), settings.atmosphereMie)
        GLES30.glUniform1f(compProg.loc("uStorm"), env.storm)
        GLES30.glUniform1f(compProg.loc("uStormLightning"), lightning)
        GLES30.glUniform1f(compProg.loc("uNightAmbience"), settings.nightAmbience)
        GLES30.glUniform1f(compProg.loc("uSunCorona"), settings.sunCorona)
        GLES30.glUniform1f(compProg.loc("uExposure"), settings.exposure)
        GLES30.glUniform1i(compProg.loc("uOutputLinearHdr"), outputLinearHdr)

        quad.draw()

        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(true)
    }

    private fun renderPbrObjects(
        liveObjects: List<SceneObject>,
        liveAssets: List<ProjectAsset>,
        settings: RenderSettings,
        liveSelected: String?,
        env: AtmosphereParams,
        localLights: List<SceneObject>,
        windX: Float,
        windZ: Float,
        elapsed: Float,
        lightning: Float,
        contactShadowsReady: Boolean,
        gtaoReady: Boolean,
        outputLinearHdr: Int,
        transmissivePass: Int = -1,
        refractionColorTexId: Int = 0,
        refractionDepthTexId: Int = 0
    ) {
        val prog = pbrProgram ?: return
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(true)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        GLES30.glDisable(GLES30.GL_BLEND)
        prog.use()

        val qualityTier = when (settings.quality) {
            RenderQuality.PERFORMANCE -> 0
            RenderQuality.BALANCED -> 1
            RenderQuality.HIGH -> 2
            RenderQuality.ULTRA -> 3
            RenderQuality.EXTREME -> 4
        }

        GLES30.glUniformMatrix4fv(prog.loc("uViewProj"), 1, false, viewProjMatrix, 0)
        GLES30.glUniform3fv(prog.loc("uCameraPos"), 1, camPos, 0)
        GLES30.glUniform2f(prog.loc("uViewportSize"), viewportW.toFloat(), viewportH.toFloat())
        GLES30.glUniform1i(prog.loc("uQualityTier"), qualityTier)
        GLES30.glUniform1f(prog.loc("uTime"), elapsed)
        GLES30.glUniform1f(prog.loc("uShadowSoftness"), settings.shadowSoftness.coerceIn(RenderBounds.SHADOW_SOFTNESS.start, RenderBounds.SHADOW_SOFTNESS.endInclusive))
        GLES30.glUniform3fv(prog.loc("uSunDir"), 1, env.sunDir, 0)
        GLES30.glUniform3fv(prog.loc("uSunColor"), 1, env.sunColor, 0)
        GLES30.glUniform1f(prog.loc("uSunIntensity"), env.sunIntensity)
        GLES30.glUniform3fv(prog.loc("uHemiSky"), 1, env.hemiSky, 0)
        GLES30.glUniform3fv(prog.loc("uHemiGround"), 1, env.hemiGround, 0)
        GLES30.glUniform1f(prog.loc("uHemiIntensity"), env.hemiIntensity)
        GLES30.glUniform1f(prog.loc("uAmbientIntensity"), env.ambientIntensity)
        val envInt = when (settings.quality) {
            RenderQuality.HIGH, RenderQuality.ULTRA, RenderQuality.EXTREME -> 1.0f
            RenderQuality.PERFORMANCE -> 0.55f
            RenderQuality.BALANCED -> 0.78f
        }
        GLES30.glUniform1f(prog.loc("uEnvIntensity"), envInt)
        GLES30.glUniform1f(prog.loc("uExposure"), settings.exposure)
        GLES30.glUniform1i(prog.loc("uOutputLinearHdr"), outputLinearHdr)

        // Screen-space Refraction for transmissive glass objects
        val hasRefraction = transmissivePass == 1 && refractionColorTexId != 0 && refractionDepthTexId != 0
        GLES30.glUniform1i(prog.loc("uHasRefraction"), if (hasRefraction) 1 else 0)
        GLES30.glUniform1f(prog.loc("uNearPlane"), 0.1f)
        GLES30.glUniform1f(prog.loc("uFarPlane"), 220f)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE14)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (hasRefraction) refractionColorTexId else 0)
        GLES30.glUniform1i(prog.loc("uRefractionTex"), 14)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE15)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (hasRefraction) refractionDepthTexId else 0)
        GLES30.glUniform1i(prog.loc("uRefractionDepthTex"), 15)

        // Visible Water Volume bounding boxes for underwater Voronoi caustics projected onto opaque submerged surfaces
        val waterVolumes = liveObjects.filter { it.visible && it.type == ObjectKind.WATER }.take(4)
        var validWaterVols = 0
        for (wObj in waterVolumes) {
            val wm = worldMatrixCache[wObj.id] ?: continue
            val hx = abs(wObj.scale.x).coerceAtLeast(0.15f) * 0.5f
            val hy = abs(wObj.scale.y).coerceAtLeast(0.15f) * 0.5f
            val hz = abs(wObj.scale.z).coerceAtLeast(0.15f) * 0.5f
            val preset = wObj.waterPreset ?: WaterPreset.CALM_LAKE
            val caustInt = (wObj.waterCausticIntensity ?: preset.causticIntensity).coerceIn(0f, 2.5f)
            val caustScale = (wObj.waterCausticScale ?: 1.0f).coerceIn(0.3f, 3.0f)
            GLES30.glUniform4f(prog.loc("uWaterBoundsMin[$validWaterVols]"), wm[12] - hx, wm[13] - hy, wm[14] - hz, caustInt)
            GLES30.glUniform4f(prog.loc("uWaterBoundsMax[$validWaterVols]"), wm[12] + hx, wm[13] + hy, wm[14] + hz, caustScale)
            validWaterVols++
        }
        GLES30.glUniform1i(prog.loc("uWaterVolumeCount"), validWaterVols)

        // L1 SH GI probe + Box-projected Mipmapped Cubemap
        GLES30.glUniform3fv(prog.loc("uSh0"), 1, sh0, 0)
        GLES30.glUniform3fv(prog.loc("uSh1X"), 1, sh1X, 0)
        GLES30.glUniform3fv(prog.loc("uSh1Y"), 1, sh1Y, 0)
        GLES30.glUniform3fv(prog.loc("uSh1Z"), 1, sh1Z, 0)
        GLES30.glUniform3fv(prog.loc("uProbeCenter"), 1, probeCenter, 0)
        GLES30.glUniform3fv(prog.loc("uProbeBoxMin"), 1, probeBoxMin, 0)
        GLES30.glUniform3fv(prog.loc("uProbeBoxMax"), 1, probeBoxMax, 0)
        GLES30.glUniform1i(prog.loc("uHasEnvCubemap"), if (envCubemap.texId != 0) 1 else 0)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE11)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_CUBE_MAP, envCubemap.texId)
        GLES30.glUniform1i(prog.loc("uEnvCubemap"), 11)

        // CSM Shadow Maps (raw depth textures bound as sampler2D for PCSS contact-hardening soft shadows)
        val csmFbos = csmShadowFbos
        val dummyShadowTex = dummyShadowFbo?.depthTexId ?: 0
        val shadowsOn = settings.shadows && csmFbos != null
        GLES30.glUniform1i(prog.loc("uShadowsEnabled"), if (shadowsOn) 1 else 0)
        GLES30.glUniform1i(prog.loc("uCascadeCount"), activeCascadeCount)
        GLES30.glUniformMatrix4fv(prog.loc("uLightSpaceMatrix0"), 1, false, csmMatrices[0], 0)
        GLES30.glUniformMatrix4fv(prog.loc("uLightSpaceMatrix1"), 1, false, csmMatrices[1], 0)
        GLES30.glUniformMatrix4fv(prog.loc("uLightSpaceMatrix2"), 1, false, csmMatrices[2], 0)
        GLES30.glUniform3fv(prog.loc("uCascadeTexelWorld"), 1, csmTexelWorld, 0)
        GLES30.glUniform1f(prog.loc("uShadowMapSize"), activeCsmSize.toFloat())

        GLES30.glActiveTexture(GLES30.GL_TEXTURE5)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (shadowsOn) csmFbos!![0].depthTexId else dummyShadowTex)
        GLES30.glUniform1i(prog.loc("uShadowMap0"), 5)

        GLES30.glActiveTexture(GLES30.GL_TEXTURE6)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (shadowsOn && activeCascadeCount > 1) csmFbos!![1].depthTexId else dummyShadowTex)
        GLES30.glUniform1i(prog.loc("uShadowMap1"), 6)

        GLES30.glActiveTexture(GLES30.GL_TEXTURE7)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (shadowsOn && activeCascadeCount > 2) csmFbos!![2].depthTexId else dummyShadowTex)
        GLES30.glUniform1i(prog.loc("uShadowMap2"), 7)

        // Spot Shadows (High+)
        val spotFbos = spotShadowFbos
        val spotsOn = shadowsOn && spotFbos != null && activeSpotShadowCount > 0
        GLES30.glUniform1i(prog.loc("uSpotShadowCount"), if (spotsOn) activeSpotShadowCount else 0)
        GLES30.glUniform1i(prog.loc("uSpotShadowLightIdx0"), activeSpotLightIndices[0])
        GLES30.glUniform1i(prog.loc("uSpotShadowLightIdx1"), activeSpotLightIndices[1])
        GLES30.glUniformMatrix4fv(prog.loc("uSpotShadowMatrix0"), 1, false, spotMatrices[0], 0)
        GLES30.glUniformMatrix4fv(prog.loc("uSpotShadowMatrix1"), 1, false, spotMatrices[1], 0)
        GLES30.glUniform1f(prog.loc("uSpotShadowMapSize"), activeSpotSize.toFloat())

        GLES30.glActiveTexture(GLES30.GL_TEXTURE9)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (spotsOn) spotFbos!![0].depthTexId else dummyShadowTex)
        GLES30.glUniform1i(prog.loc("uSpotShadowMap0"), 9)

        GLES30.glActiveTexture(GLES30.GL_TEXTURE10)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (spotsOn && activeSpotShadowCount > 1) spotFbos!![1].depthTexId else dummyShadowTex)
        GLES30.glUniform1i(prog.loc("uSpotShadowMap1"), 10)

        // Contact Shadows + Half-res GTAO
        GLES30.glUniform1i(prog.loc("uContactShadowsEnabled"), if (contactShadowsReady) 1 else 0)
        GLES30.glUniform1i(prog.loc("uGtaoEnabled"), if (gtaoReady) 1 else 0)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE12)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (contactShadowsReady && depthNormalFbo != null) depthNormalFbo!!.depthTexId else 0)
        GLES30.glUniform1i(prog.loc("uSceneDepthTex"), 12)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE13)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (gtaoReady && gtaoFbo != null) gtaoFbo!!.colorTexId else 0)
        GLES30.glUniform1i(prog.loc("uGtaoTex"), 13)

        // Cloud Weather Map Shadows
        GLES30.glUniform1f(prog.loc("uCloudTime"), elapsed)
        GLES30.glUniform1f(prog.loc("uCloudCoverage"), env.coverage)
        GLES30.glUniform1f(prog.loc("uCloudDensity"), env.density)
        GLES30.glUniform1f(prog.loc("uCloudBase"), env.cloudBase)
        GLES30.glUniform2f(prog.loc("uCloudWind"), windX, windZ)
        GLES30.glUniform1i(
            prog.loc("uCloudShadowsEnabled"),
            if (settings.cloudShadows && nubisSystem.weatherMapTexId != 0) 1 else 0
        )
        GLES30.glActiveTexture(GLES30.GL_TEXTURE8)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, nubisSystem.weatherMapTexId)
        GLES30.glUniform1i(prog.loc("uWeatherMap"), 8)

        GLES30.glUniform3fv(prog.loc("uSkyTop"), 1, env.skyTop, 0)
        GLES30.glUniform3fv(prog.loc("uSkyHorizon"), 1, env.skyHorizon, 0)
        GLES30.glUniform1f(prog.loc("uRayleighScale"), settings.atmosphereRayleigh)
        GLES30.glUniform1f(prog.loc("uMieScale"), settings.atmosphereMie)
        GLES30.glUniform1f(prog.loc("uStormLightning"), lightning)

        GLES30.glUniform3fv(prog.loc("uFogColor"), 1, env.fogColor, 0)
        GLES30.glUniform1f(prog.loc("uFogNear"), env.fogNear)
        GLES30.glUniform1f(prog.loc("uFogFar"), env.fogFar)

        // Upload up to 4 visible local lights (POINT / SPOT — SUN drives main directional sun)
        GLES30.glUniform1i(prog.loc("uLocalLightCount"), localLights.size)
        for ((idx, light) in localLights.withIndex()) {
            val lw = worldMatrixCache[light.id] ?: continue
            val lPos = floatArrayOf(lw[12], lw[13], lw[14])
            val lCol = Math3D.parseHexColor(light.color)
            GLES30.glUniform3fv(prog.loc("uLocalLightPos[$idx]"), 1, lPos, 0)
            GLES30.glUniform3fv(prog.loc("uLocalLightColor[$idx]"), 1, lCol, 0)
            GLES30.glUniform1f(prog.loc("uLocalLightIntensity[$idx]"), light.lightIntensity ?: 45f)
            GLES30.glUniform1f(prog.loc("uLocalLightDistance[$idx]"), light.lightDistance ?: 18f)
            GLES30.glUniform1i(prog.loc("uLocalLightType[$idx]"), if (light.lightType == LightType.SPOT) 1 else 0)
            val downDir = FloatArray(4)
            Matrix.multiplyMV(downDir, 0, lw, 0, floatArrayOf(0f, -1f, 0f, 0f), 0)
            val d3 = floatArrayOf(downDir[0], downDir[1], downDir[2]).also { Math3D.normalize3(it) }
            GLES30.glUniform3fv(prog.loc("uLocalLightDir[$idx]"), 1, d3, 0)
            val angleRad = Math.toRadians((light.lightAngle ?: 38f).toDouble()).toFloat()
            GLES30.glUniform1f(prog.loc("uLocalLightCosAngle[$idx]"), cos(angleRad))
        }

        val modelLoc = prog.loc("uModel")
        val baseColorLoc = prog.loc("uBaseColor")
        val roughLoc = prog.loc("uRoughness")
        val metalLoc = prog.loc("uMetalness")
        val microLoc = prog.loc("uMicroDetail")
        val wetLoc = prog.loc("uWetness")
        val transLoc = prog.loc("uTransmission")
        val iorLoc = prog.loc("uIor")
        val dispLoc = prog.loc("uDispersion")
        val emissiveLoc = prog.loc("uEmissive")
        val emissiveIntLoc = prog.loc("uEmissiveIntensity")

        val helperKinds = setOf(ObjectKind.LIGHT, ObjectKind.EFFECT, ObjectKind.AUDIO_SOURCE, ObjectKind.AUDIO_LISTENER, ObjectKind.UI_ELEMENT)
        val drawList = if (transmissivePass == 1) {
            liveObjects
                .filter { it.visible && it.type != ObjectKind.GROUP && it.type != ObjectKind.WATER && it.type !in helperKinds && (it.transmission ?: 0f) > 0.02f }
                .sortedByDescending { obj ->
                    val w = worldMatrixCache[obj.id]
                    val dx = (w?.get(12) ?: obj.position.x) - camPos[0]
                    val dy = (w?.get(13) ?: obj.position.y) - camPos[1]
                    val dz = (w?.get(14) ?: obj.position.z) - camPos[2]
                    dx * dx + dy * dy + dz * dz
                }
        } else {
            liveObjects
        }

        for (obj in drawList) {
            if (!obj.visible || obj.type == ObjectKind.GROUP || obj.type == ObjectKind.WATER) continue
            val world = worldMatrixCache[obj.id] ?: continue

            if (obj.type in helperKinds) {
                if (transmissivePass <= 0) {
                    renderHelperNode(obj, world, elapsed)
                    prog.use()
                }
                continue
            }

            val objTrans = (obj.transmission ?: 0f).coerceIn(0f, 1f)
            if (transmissivePass == 0 && objTrans > 0.02f) continue

            GLES30.glUniformMatrix4fv(modelLoc, 1, false, world, 0)
            GLES30.glUniform1f(microLoc, (obj.microDetail ?: 0f).coerceIn(0f, 1f))
            GLES30.glUniform1f(wetLoc, (obj.wetness ?: 0f).coerceIn(0f, 1f))
            GLES30.glUniform1f(transLoc, objTrans)
            GLES30.glUniform1f(iorLoc, (obj.ior ?: 1.5f).coerceIn(1f, 2.4f))
            GLES30.glUniform1f(dispLoc, (obj.dispersion ?: 0f).coerceIn(0f, 1f))

            val selected = obj.id == liveSelected && !playing
            if (selected) {
                val sel = Math3D.parseHexColor("#263b20")
                GLES30.glUniform3fv(emissiveLoc, 1, sel, 0)
                GLES30.glUniform1f(emissiveIntLoc, 0.75f)
            } else {
                GLES30.glUniform3f(emissiveLoc, 0f, 0f, 0f)
                GLES30.glUniform1f(emissiveIntLoc, 0f)
            }

            bindTextureSlot(prog, "uHasNormalMap", "uNormalMap", 1, obj.normalMapAssetId, liveAssets)
            bindTextureSlot(prog, "uHasRoughnessMap", "uRoughnessMap", 2, obj.roughnessMapAssetId, liveAssets)
            bindTextureSlot(prog, "uHasMetalnessMap", "uMetalnessMap", 3, obj.metalnessMapAssetId, liveAssets)
            bindTextureSlot(prog, "uHasAoMap", "uAoMap", 4, obj.aoMapAssetId, liveAssets)

            if (obj.type == ObjectKind.MODEL) {
                val parts = getOrLoadModelParts(obj.assetId, liveAssets)
                for (part in parts) {
                    val col = if (obj.materialColor != null) {
                        Math3D.parseHexColor(obj.materialColor)
                    } else {
                        floatArrayOf(part.baseColorFactor[0], part.baseColorFactor[1], part.baseColorFactor[2])
                    }
                    GLES30.glUniform3fv(baseColorLoc, 1, col, 0)
                    GLES30.glUniform1f(roughLoc, obj.roughness ?: part.roughnessFactor)
                    GLES30.glUniform1f(metalLoc, obj.metalness ?: part.metallicFactor)

                    val overrideTex = resolveTextureId(obj.textureAssetId, liveAssets)
                    val activeBaseTex = overrideTex ?: part.embeddedTexId
                    if (activeBaseTex != null) {
                        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
                        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, activeBaseTex)
                        GLES30.glUniform1i(prog.loc("uBaseMap"), 0)
                        GLES30.glUniform1i(prog.loc("uHasBaseMap"), 1)
                    } else {
                        GLES30.glUniform1i(prog.loc("uHasBaseMap"), 0)
                    }
                    part.mesh.draw()
                }
            } else {
                val col = Math3D.parseHexColor(obj.materialColor ?: obj.color)
                GLES30.glUniform3fv(baseColorLoc, 1, col, 0)
                GLES30.glUniform1f(roughLoc, obj.roughness ?: 0.72f)
                GLES30.glUniform1f(metalLoc, obj.metalness ?: 0.05f)
                bindTextureSlot(prog, "uHasBaseMap", "uBaseMap", 0, obj.textureAssetId, liveAssets)
                drawObjectGeometry(obj)
            }
        }

        // Play mode runtime player capsule
        if (playing && transmissivePass <= 0) {
            val playerWorld = Math3D.composeMatrix(
                Vec3(playerPos[0], playerPos[1] + 0.72f, playerPos[2]),
                Vec3(),
                Vec3(1f, 1f, 1f)
            )
            GLES30.glUniformMatrix4fv(modelLoc, 1, false, playerWorld, 0)
            val pCol = Math3D.parseHexColor("#f0b34b")
            GLES30.glUniform3fv(baseColorLoc, 1, pCol, 0)
            GLES30.glUniform1f(roughLoc, 0.72f)
            GLES30.glUniform1f(metalLoc, 0.05f)
            GLES30.glUniform1f(microLoc, 0f)
            GLES30.glUniform1f(wetLoc, 0f)
            GLES30.glUniform1f(transLoc, 0f)
            GLES30.glUniform1f(iorLoc, 1.5f)
            GLES30.glUniform1f(dispLoc, 0f)
            GLES30.glUniform3f(emissiveLoc, 0f, 0f, 0f)
            GLES30.glUniform1f(emissiveIntLoc, 0f)
            GLES30.glUniform1i(prog.loc("uHasBaseMap"), 0)
            GLES30.glUniform1i(prog.loc("uHasNormalMap"), 0)
            GLES30.glUniform1i(prog.loc("uHasRoughnessMap"), 0)
            GLES30.glUniform1i(prog.loc("uHasMetalnessMap"), 0)
            GLES30.glUniform1i(prog.loc("uHasAoMap"), 0)
            capsuleMesh?.draw()
        }
    }

    private fun renderSsrCompositePass(hdrFbo: CompactHdrFbo, settings: RenderSettings, applySsr: Boolean) {
        val prog = ssrCompositeProgram ?: return
        val dnFbo = depthNormalFbo
        val quad = fullscreenQuad ?: return

        GLES30.glBindFramebuffer(GLES30.GL_FRAMEBUFFER, 0)
        GLES30.glViewport(0, 0, viewportW, viewportH)
        GLES30.glDisable(GLES30.GL_DEPTH_TEST)
        GLES30.glDepthMask(false)
        GLES30.glDisable(GLES30.GL_CULL_FACE)
        GLES30.glDisable(GLES30.GL_BLEND)

        prog.use()
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, hdrFbo.colorTexId)
        GLES30.glUniform1i(prog.loc("uSceneHdrTex"), 0)

        GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (applySsr && dnFbo != null) dnFbo.depthTexId else hdrFbo.depthTexId)
        GLES30.glUniform1i(prog.loc("uSceneDepthTex"), 1)

        GLES30.glActiveTexture(GLES30.GL_TEXTURE2)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, if (applySsr && dnFbo != null) dnFbo.normalTexId else hdrFbo.colorTexId)
        GLES30.glUniform1i(prog.loc("uSceneNormalTex"), 2)

        GLES30.glUniformMatrix4fv(prog.loc("uViewProj"), 1, false, viewProjMatrix, 0)
        GLES30.glUniformMatrix4fv(prog.loc("uInvViewProj"), 1, false, invViewProjMatrix, 0)
        GLES30.glUniform3fv(prog.loc("uCameraPos"), 1, camPos, 0)
        GLES30.glUniform1f(prog.loc("uExposure"), settings.exposure)
        val ssrStr = if (applySsr && dnFbo != null) {
            if (settings.quality == RenderQuality.EXTREME) 0.85f else 0.65f
        } else 0f
        GLES30.glUniform1f(prog.loc("uSsrStrength"), ssrStr)

        quad.draw()
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glDepthMask(true)
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
    }

    private fun renderHelperNode(obj: SceneObject, world: FloatArray, elapsed: Float) {
        val uProg = unlitProgram ?: return
        uProg.use()
        val mvp = FloatArray(16)
        val col = Math3D.parseHexColor(obj.color)

        when (obj.type) {
            ObjectKind.LIGHT -> {
                Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, world, 0)
                GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
                GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 1f)
                GLES30.glUniform4f(uProg.loc("uColor"), col[0], col[1], col[2], 1f)
                if (obj.lightType == LightType.SPOT) {
                    coneMesh?.draw()
                } else {
                    lightMarkerMesh?.draw()
                }
            }
            ObjectKind.UI_ELEMENT -> {
                Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, world, 0)
                GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
                GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 1f)
                GLES30.glUniform4f(uProg.loc("uColor"), col[0] * 0.35f, col[1] * 0.45f, col[2] * 0.55f, 0.85f)
                squareForwardMesh?.draw()
                GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 0f)
                GLES30.glLineWidth(3f)
                uiFrameLines?.draw(GLES30.GL_LINES)
            }
            ObjectKind.EFFECT -> {
                when (obj.effectKind ?: EffectKind.PARTICLE_EMITTER) {
                    EffectKind.PARTICLE_EMITTER -> {
                        val count = ((obj.effectRate ?: 24f) / 3f).toInt().coerceIn(5, 16)
                        val strength = (obj.effectStrength ?: 1.5f).coerceIn(0.2f, 4f)
                        for (i in 0 until count) {
                            val phase = ((elapsed * 0.85f + i.toFloat() / count) % 1f)
                            val angle = i * 2.399f + elapsed * 0.8f
                            val rad = phase * 0.65f * strength
                            val px = cos(angle) * rad
                            val py = phase * 1.4f * strength
                            val pz = sin(angle) * rad
                            val pLocal = FloatArray(16).apply {
                                Matrix.setIdentityM(this, 0)
                                Matrix.translateM(this, 0, px, py, pz)
                                val sc = (1f - phase * 0.7f) * 0.45f
                                Matrix.scaleM(this, 0, sc, sc, sc)
                            }
                            val pWorld = FloatArray(16)
                            Matrix.multiplyMM(pWorld, 0, world, 0, pLocal, 0)
                            Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, pWorld, 0)
                            GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
                            GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 1f)
                            GLES30.glUniform4f(uProg.loc("uColor"), col[0], col[1], col[2], 1f)
                            lightMarkerMesh?.draw()
                        }
                    }
                    EffectKind.TRAIL_RENDERER -> {
                        val strength = (obj.effectStrength ?: 1.5f).coerceIn(0.2f, 4f)
                        for (i in 0 until 8) {
                            val t = elapsed * 2.2f - i * 0.22f
                            val pLocal = FloatArray(16).apply {
                                Matrix.setIdentityM(this, 0)
                                Matrix.translateM(this, 0, sin(t) * 0.6f * strength, cos(t * 0.7f) * 0.2f, -i * 0.24f)
                                val sc = (1f - i / 9f) * 0.7f
                                Matrix.scaleM(this, 0, sc, sc, sc)
                            }
                            val pWorld = FloatArray(16)
                            Matrix.multiplyMM(pWorld, 0, world, 0, pLocal, 0)
                            Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, pWorld, 0)
                            GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
                            GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 1f)
                            GLES30.glUniform4f(uProg.loc("uColor"), col[0], col[1], col[2], 1f)
                            lightMarkerMesh?.draw()
                        }
                    }
                    EffectKind.WIND_EFFECT -> {
                        Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, world, 0)
                        GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
                        GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 0f)
                        GLES30.glLineWidth(4f)
                        windEffectLines?.draw(GLES30.GL_LINES)
                    }
                }
            }
            ObjectKind.AUDIO_SOURCE, ObjectKind.AUDIO_LISTENER -> {
                Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, world, 0)
                GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
                GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 1f)
                GLES30.glUniform4f(uProg.loc("uColor"), col[0], col[1], col[2], 1f)
                lightMarkerMesh?.draw()
                // Pulsing acoustic wave ring
                val pulse = ((elapsed * 0.9f) % 1f)
                val ringScale = 0.5f + pulse * 1.4f
                val ringLocal = FloatArray(16).apply {
                    Matrix.setIdentityM(this, 0)
                    Matrix.scaleM(this, 0, ringScale, ringScale, ringScale)
                }
                val ringWorld = FloatArray(16)
                Matrix.multiplyMM(ringWorld, 0, world, 0, ringLocal, 0)
                Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, ringWorld, 0)
                GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
                GLES30.glUniform4f(uProg.loc("uColor"), col[0], col[1], col[2], 1f)
                torusMesh?.draw()
            }
            else -> Unit
        }
    }

    private fun drawObjectGeometry(obj: SceneObject) {
        when (obj.type) {
            ObjectKind.CUBE -> cubeMesh?.draw()
            ObjectKind.SPHERE -> sphereMesh?.draw()
            ObjectKind.CYLINDER -> cylinderMesh?.draw()
            ObjectKind.CONE -> coneMesh?.draw()
            ObjectKind.CIRCLE -> circleMesh?.draw()
            ObjectKind.TORUS -> torusMesh?.draw()
            ObjectKind.CAPSULE -> capsuleMesh?.draw()
            ObjectKind.HALF_CAPSULE -> halfCapsuleMesh?.draw()
            ObjectKind.SQUARE -> squareMesh?.draw()
            ObjectKind.SQUARE_FORWARD -> squareForwardMesh?.draw()
            ObjectKind.PLANE -> planeMesh?.draw()
            ObjectKind.WATER -> waterMesh?.draw()
            ObjectKind.TERRAIN -> terrainCache[obj.id]?.second?.draw()
            ObjectKind.MODEL -> {
                val parts = modelCache[obj.assetId] ?: return
                for (p in parts) p.mesh.draw()
            }
            ObjectKind.GROUP, ObjectKind.LIGHT, ObjectKind.UI_ELEMENT,
            ObjectKind.EFFECT, ObjectKind.AUDIO_SOURCE, ObjectKind.AUDIO_LISTENER -> Unit
        }
    }

    private fun bindTextureSlot(
        prog: GlProgram,
        hasUniform: String,
        samplerUniform: String,
        unit: Int,
        assetId: String?,
        liveAssets: List<ProjectAsset>
    ) {
        val texId = resolveTextureId(assetId, liveAssets)
        if (texId != null) {
            GLES30.glActiveTexture(GLES30.GL_TEXTURE0 + unit)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, texId)
            GLES30.glUniform1i(prog.loc(samplerUniform), unit)
            GLES30.glUniform1i(prog.loc(hasUniform), 1)
        } else {
            GLES30.glUniform1i(prog.loc(hasUniform), 0)
        }
    }

    private fun resolveTextureId(assetId: String?, liveAssets: List<ProjectAsset>): Int? {
        if (assetId.isNullOrBlank()) return null
        textureCache[assetId]?.let { return it }
        val asset = liveAssets.firstOrNull { it.id == assetId && it.kind == AssetKind.TEXTURE } ?: return null
        val bytes = AssetImporter.decodeDataUrl(asset.dataUrl) ?: return null
        val texId = GlTextureUtils.load2DTextureFromBytes(bytes) ?: return null
        textureCache[assetId] = texId
        return texId
    }

    private fun getOrLoadModelParts(assetId: String?, liveAssets: List<ProjectAsset>): List<CachedModelPart> {
        if (assetId.isNullOrBlank()) return emptyList()
        modelCache[assetId]?.let { return it }
        val asset = liveAssets.firstOrNull { it.id == assetId && it.kind == AssetKind.MODEL } ?: return emptyList()
        val parsed = GltfParser.parseModelAsset(asset.mimeType, asset.dataUrl)
        val built = parsed.map { prim ->
            val texId = prim.baseColorImageBytes?.let { GlTextureUtils.load2DTextureFromBytes(it) }
            CachedModelPart(
                mesh = GpuMesh(prim.mesh),
                rawMesh = prim.mesh,
                baseColorFactor = prim.baseColorFactor,
                metallicFactor = prim.metallicFactor,
                roughnessFactor = prim.roughnessFactor,
                embeddedTexId = texId
            )
        }
        modelCache[assetId] = built
        return built
    }

    private fun renderGridAndAxes() {
        val uProg = unlitProgram ?: return
        uProg.use()
        GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, viewProjMatrix, 0)
        GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 0f)
        GLES30.glLineWidth(1.5f)
        gridLines?.draw(GLES30.GL_LINES)
        GLES30.glLineWidth(3.0f)
        axesLines?.draw(GLES30.GL_LINES)
    }

    private fun renderTransformGizmo(selectedId: String) {
        val uProg = unlitProgram ?: return
        val axes = gizmoAxisLines ?: return
        val world = worldMatrixCache[selectedId] ?: return
        val pos = floatArrayOf(world[12], world[13], world[14])

        val gizmoModel = FloatArray(16).apply {
            Matrix.setIdentityM(this, 0)
            Matrix.translateM(this, 0, pos[0], pos[1], pos[2])
        }
        val mvp = FloatArray(16)
        Matrix.multiplyMM(mvp, 0, viewProjMatrix, 0, gizmoModel, 0)

        GLES30.glDisable(GLES30.GL_DEPTH_TEST)
        uProg.use()
        GLES30.glUniformMatrix4fv(uProg.loc("uMVP"), 1, false, mvp, 0)
        GLES30.glUniform1f(uProg.loc("uUseUniformColor"), 0f)
        GLES30.glLineWidth(6f)
        axes.forEach { it.draw(GLES30.GL_LINES) }
        GLES30.glEnable(GLES30.GL_DEPTH_TEST)
    }

    // --- Touch / Camera / Gizmo Interaction ---

    fun onOrbitDrag(dx: Float, dy: Float) {
        if (playing) return
        camYaw -= dx * 0.006f
        camPitch = (camPitch + dy * 0.006f).coerceIn(-1.45f, 1.45f)
    }

    fun onPanDrag(dx: Float, dy: Float) {
        if (playing) return
        val right = floatArrayOf(cos(camYaw), 0f, -sin(camYaw))
        val forward = floatArrayOf(sin(camYaw), 0f, cos(camYaw))
        val speed = camDistance * 0.0014f
        camTarget[0] -= (right[0] * dx - forward[0] * dy) * speed
        camTarget[2] -= (right[2] * dx - forward[2] * dy) * speed
    }

    fun onPinchZoom(scaleFactor: Float) {
        if (playing || scaleFactor <= 0f) return
        camDistance = (camDistance / scaleFactor).coerceIn(2f, 90f)
    }

    fun beginTouchDown(x: Float, y: Float) {
        glDraggingGizmo = tryBeginGizmoDrag(x, y)
    }

    fun cancelGizmoOnMultiTouch() {
        if (glDraggingGizmo) {
            onGizmoEnd()
            glDraggingGizmo = false
        }
    }

    fun handleSingleTouchMove(x: Float, y: Float, dx: Float, dy: Float) {
        if (glDraggingGizmo) {
            onGizmoDrag(x, y)
        } else {
            onOrbitDrag(dx, dy)
        }
    }

    fun handleTouchUp(isTapCandidate: Boolean, x: Float, y: Float) {
        val wasDraggingGizmo = glDraggingGizmo
        if (wasDraggingGizmo) {
            onGizmoEnd()
            glDraggingGizmo = false
        } else if (isTapCandidate) {
            onTap(x, y)
        }
    }

    fun tryBeginGizmoDrag(x: Float, y: Float): Boolean {
        if (playing || tool == TransformTool.SELECT) return false
        val id = selectedId ?: return false
        val obj = objects.firstOrNull { it.id == id } ?: return false
        val world = worldMatrixCache[id] ?: return false
        val origin = floatArrayOf(world[12], world[13], world[14])
        val ray = Math3D.screenToRay(x, y, viewportW, viewportH, viewMatrix, projMatrix)

        val axisDirs = arrayOf(
            floatArrayOf(1f, 0f, 0f),
            floatArrayOf(0f, 1f, 0f),
            floatArrayOf(0f, 0f, 1f)
        )
        var bestAxis = -1
        var bestDist = 0.42f
        var bestParam = 0f
        for (a in 0..2) {
            val (t, dist) = Math3D.closestAxisParam(ray, origin, axisDirs[a])
            if (t in -0.2f..2.1f && dist < bestDist) {
                bestDist = dist
                bestAxis = a
                bestParam = t
            }
        }
        if (bestAxis < 0) return false
        activeGizmoAxis = bestAxis
        gizmoDragStartParam = bestParam
        gizmoDragOrigin = origin.copyOf()
        val snapshot = TransformSnapshot(obj.position, obj.rotation, obj.scale)
        gizmoInitialTransform = snapshot
        gizmoLastTransform = snapshot
        return true
    }

    fun onGizmoDrag(x: Float, y: Float) {
        val axis = activeGizmoAxis
        val init = gizmoInitialTransform ?: return
        val id = selectedId ?: return
        if (axis !in 0..2) return
        val origin = gizmoDragOrigin
        val axisDir = when (axis) {
            0 -> floatArrayOf(1f, 0f, 0f)
            1 -> floatArrayOf(0f, 1f, 0f)
            else -> floatArrayOf(0f, 0f, 1f)
        }
        val ray = Math3D.screenToRay(x, y, viewportW, viewportH, viewMatrix, projMatrix)
        val (param, _) = Math3D.closestAxisParam(ray, origin, axisDir)
        val delta = param - gizmoDragStartParam

        val next = when (tool) {
            TransformTool.MOVE -> {
                val p = init.position
                val updated = when (axis) {
                    0 -> p.copy(x = p.x + delta)
                    1 -> p.copy(y = p.y + delta)
                    else -> p.copy(z = p.z + delta)
                }
                init.copy(position = updated)
            }
            TransformTool.ROTATE -> {
                val r = init.rotation
                val degDelta = delta * 45f
                val updated = when (axis) {
                    0 -> r.copy(x = r.x + degDelta)
                    1 -> r.copy(y = r.y + degDelta)
                    else -> r.copy(z = r.z + degDelta)
                }
                init.copy(rotation = updated)
            }
            TransformTool.SCALE -> {
                val s = init.scale
                val factor = (1f + delta * 0.6f).coerceAtLeast(0.05f)
                val updated = when (axis) {
                    0 -> s.copy(x = (s.x * factor).coerceAtLeast(0.05f))
                    1 -> s.copy(y = (s.y * factor).coerceAtLeast(0.05f))
                    else -> s.copy(z = (s.z * factor).coerceAtLeast(0.05f))
                }
                init.copy(scale = updated)
            }
            TransformTool.SELECT -> init
        }
        gizmoLastTransform = next
        onTransformObject(id, next, false)
    }

    fun onGizmoEnd() {
        val id = selectedId
        val last = gizmoLastTransform
        val wasActive = activeGizmoAxis != -1
        activeGizmoAxis = -1
        gizmoInitialTransform = null
        gizmoLastTransform = null
        if (wasActive && id != null && last != null) {
            onTransformObject(id, last, true)
        }
    }

    fun onTap(x: Float, y: Float) {
        if (playing) return
        val ray = Math3D.screenToRay(x, y, viewportW, viewportH, viewMatrix, projMatrix)
        var bestId: String? = null
        var bestDist = Float.MAX_VALUE

        for (obj in objects) {
            if (!obj.visible || obj.type == ObjectKind.GROUP) continue
            val world = worldMatrixCache[obj.id] ?: continue
            val bounds = when (obj.type) {
                ObjectKind.CUBE -> cubeMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.SPHERE -> sphereMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.CYLINDER -> cylinderMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.CONE -> coneMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.CIRCLE -> circleMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.TORUS -> torusMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.CAPSULE -> capsuleMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.HALF_CAPSULE -> halfCapsuleMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.SQUARE -> squareMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.SQUARE_FORWARD, ObjectKind.UI_ELEMENT -> squareForwardMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.PLANE -> planeMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.WATER -> waterMesh?.let { it.minBounds to it.maxBounds }
                ObjectKind.TERRAIN -> terrainCache[obj.id]?.second?.let { it.minBounds to it.maxBounds }
                ObjectKind.LIGHT, ObjectKind.EFFECT, ObjectKind.AUDIO_SOURCE, ObjectKind.AUDIO_LISTENER ->
                    floatArrayOf(-0.35f, -0.35f, -0.35f) to floatArrayOf(0.35f, 0.35f, 0.35f)
                ObjectKind.MODEL -> {
                    val parts = modelCache[obj.assetId]
                    if (!parts.isNullOrEmpty()) {
                        parts.first().mesh.minBounds to parts.first().mesh.maxBounds
                    } else null
                }
                ObjectKind.GROUP -> null
            } ?: continue

            val dist = Math3D.intersectRayAabb(ray, world, bounds.first, bounds.second)
            if (dist != null && dist < bestDist) {
                bestDist = dist
                bestId = obj.id
            }
        }
        onSelectObject(bestId)
    }
}
