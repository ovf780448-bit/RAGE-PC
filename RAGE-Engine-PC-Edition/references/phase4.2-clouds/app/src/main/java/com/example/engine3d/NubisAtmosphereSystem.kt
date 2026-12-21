package com.example.engine3d

import com.example.model.CloudFormation
import com.example.model.RenderSettings
import com.example.model.WeatherPreset
import kotlin.math.*

/**
 * RAGE cloud-weather field.
 *
 * Builds a tileable mesoscale weather map and a conservative 3D acceleration field.
 * The weather map stores coverage / cloud morphology / precipitation / cloud-top
 * variation. The voxel volume stores macro density / empty-space distance / vertical
 * light transmission / convective height bias. Fine cloud geometry is evaluated in
 * the Nubis ray marcher from the Perlin-Worley and multi-octave Worley 3D volumes.
 */
class NubisAtmosphereSystem(private val seed: Float) {

    companion object {
        const val WEATHER_SIZE = 128
        const val VOXEL_X = 64
        const val VOXEL_Y = 16
        const val VOXEL_Z = 64
    }

    var weatherMapTexId: Int = 0
        private set
    var voxelGridTexId: Int = 0
        private set
    var thermodynamicsMapTexId: Int = 0
        private set

    private var weatherSignature: String = ""
    private var voxelSignature: String = ""
    private var cachedWeatherBytes: ByteArray? = null
    private var cachedThermodynamicsBytes: ByteArray? = null

    fun resetGlState() {
        weatherMapTexId = 0
        voxelGridTexId = 0
        thermodynamicsMapTexId = 0
        weatherSignature = ""
        voxelSignature = ""
        // Keep the CPU weather field: after EGL context recreation it can be uploaded again.
    }

    fun syncTexturesIfNeeded(settings: RenderSettings, cloudType: Int) {
        val weatherSig = buildString {
            append(settings.weather.wireName).append('|')
            append(settings.cloudFormation.wireName).append('|')
            append(cloudType).append('|')
            append(settings.cloudCoverage.toBits()).append('|')
            append(settings.precipitation.toBits())
        }
        if (weatherSig != weatherSignature || cachedWeatherBytes == null) {
            val weatherBytes = generateWeatherMapBytes(settings, cloudType)
            cachedWeatherBytes = weatherBytes
            cachedThermodynamicsBytes = generateThermodynamicsMapBytes(settings, weatherBytes, cloudType)
            weatherSignature = weatherSig
            voxelSignature = ""
            weatherMapTexId = GlTextureUtils.uploadRgba2DTexture(
                weatherMapTexId, WEATHER_SIZE, WEATHER_SIZE, weatherBytes
            )
            thermodynamicsMapTexId = GlTextureUtils.uploadRgba2DTexture(
                thermodynamicsMapTexId, WEATHER_SIZE, WEATHER_SIZE, cachedThermodynamicsBytes!!
            )
        } else {
            if (weatherMapTexId == 0) {
                weatherMapTexId = GlTextureUtils.uploadRgba2DTexture(
                    weatherMapTexId, WEATHER_SIZE, WEATHER_SIZE, cachedWeatherBytes!!
                )
            }
            if (thermodynamicsMapTexId == 0) {
                val thermoBytes = cachedThermodynamicsBytes
                    ?: generateThermodynamicsMapBytes(settings, cachedWeatherBytes!!, cloudType).also {
                        cachedThermodynamicsBytes = it
                    }
                thermodynamicsMapTexId = GlTextureUtils.uploadRgba2DTexture(
                    thermodynamicsMapTexId, WEATHER_SIZE, WEATHER_SIZE, thermoBytes
                )
            }
        }

        val voxelSig = "$weatherSig|${settings.cloudDensity.toBits()}"
        if (voxelSig != voxelSignature || voxelGridTexId == 0) {
            val weatherBytes = cachedWeatherBytes ?: return
            val voxelBytes = generateVoxelGridBytes(weatherBytes, settings, cloudType)
            voxelGridTexId = GlTextureUtils.uploadRgba3DTexture(
                voxelGridTexId, VOXEL_X, VOXEL_Y, VOXEL_Z, voxelBytes
            )
            voxelSignature = voxelSig
        }
    }

    /** Returns a short, physically-shaped lightning flash (0..1.2) for storm clouds. */
    fun computeStormLightning(settings: RenderSettings, elapsedSec: Float): Float {
        if (settings.weather != WeatherPreset.STORM && settings.cloudFormation != CloudFormation.CUMULONIMBUS) {
            return 0f
        }
        val event = floor(elapsedSec * 1.35f)
        val chance = fract(sin(event * 127.1f + seed * 0.01f) * 43758.5453f)
        if (chance < 0.885f) return 0f
        val phase = elapsedSec * 1.35f - event
        val mainFlash = exp(-phase * 18f)
        val delayedBranch = exp(-max(0f, phase - 0.075f) * 25f) * 0.62f
        val softGlow = exp(-max(0f, phase - 0.19f) * 8f) * 0.18f
        return (mainFlash + delayedBranch + softGlow).coerceIn(0f, 1.2f)
    }

    /**
     * Weather-map channels: R=coverage, G=cloud morphology, B=precipitation,
     * A=local cloud-top height. Several warped, anisotropic scales create fronts,
     * cloud streets, convective cells and naturally broken edges.
     */
    private fun generateWeatherMapBytes(settings: RenderSettings, cloudType: Int): ByteArray {
        val out = ByteArray(WEATHER_SIZE * WEATHER_SIZE * 4)
        val seedX = fract(seed * 0.1031f) * 19f
        val seedZ = fract(seed * 0.11369f) * 29f
        val requestedCoverage = settings.cloudCoverage.coerceIn(0f, 1f)
        val requestedPrecip = settings.precipitation.coerceIn(0f, 1f)

        val targetType = when (cloudType) {
            1 -> 0.10f // layered stratus / stratocumulus
            2 -> 0.22f // high ice-cloud veil
            3 -> 0.94f // deep convection
            else -> 0.55f // cumulus / fair-weather cloud fields
        }

        var index = 0
        for (z in 0 until WEATHER_SIZE) {
            val v = z.toFloat() / WEATHER_SIZE
            for (x in 0 until WEATHER_SIZE) {
                val u = x.toFloat() / WEATHER_SIZE

                // Broad pressure-front warp, followed by a finer mesoscale warp.
                val warpU = (tileableFbm2D(u, v, 2f, seedX + 1.7f, seedZ + 3.3f) - 0.5f) * 0.34f
                val warpV = (tileableFbm2D(u, v, 2f, seedX + 8.9f, seedZ + 5.1f) - 0.5f) * 0.34f
                val warpedU0 = fract(u + warpU + 2f)
                val warpedV0 = fract(v + warpV + 2f)
                val fineWarpU = (tileableFbm2D(warpedU0, warpedV0, 4f, seedX + 14.3f, seedZ + 2.7f) - 0.5f) * 0.14f
                val fineWarpV = (tileableFbm2D(warpedU0, warpedV0, 4f, seedX + 6.1f, seedZ + 17.9f) - 0.5f) * 0.14f
                val wu = fract(warpedU0 + fineWarpU + 2f)
                val wv = fract(warpedV0 + fineWarpV + 2f)

                // A sheared coordinate frame yields wind-stretched cloud streets.
                val streetU = fract(wu + wv)
                val streetV = fract(2f * wv - wu + 2f)
                val crossU = fract(2f * wu - wv + 2f)
                val crossV = fract(wu + 2f * wv)

                val synoptic = tileableFbm2D(wu, wv, 2f, seedX, seedZ)
                val streets = tileableFbm2D(streetU, streetV, 3f, seedX + 4.1f, seedZ + 9.2f)
                val meso = tileableFbm2D(crossU, crossV, 4f, seedX + 11.4f, seedZ + 7.8f)
                val ridgeRaw = 1f - abs(tileableFbm2D(wu, wv, 3f, seedX + 19.2f, seedZ + 13.7f) * 2f - 1f)
                val ridge = ridgeRaw * ridgeRaw
                val cellular = tileableFbm2D(streetU, streetV, 6f, seedX + 23.1f, seedZ + 15.6f)
                val cells = tileableWorley2D(wu, wv, 3, seedX + 2.3f, seedZ + 4.7f)

                val macro = if (cloudType == 1) {
                    synoptic * 0.33f + streets * 0.30f + cellular * 0.25f + ridge * 0.12f
                } else {
                    synoptic * 0.35f + streets * 0.27f + ridge * 0.23f + meso * 0.15f
                }
                val threshold = 0.64f - requestedCoverage * 0.46f
                val coverageRaw = clamp01((macro - threshold) * 2.62f + requestedCoverage * 0.12f)
                val coverage = coverageRaw * coverageRaw * (3f - 2f * coverageRaw)

                val morphologyNoise = tileableFbm2D(crossU, crossV, 3f, seedX + 27.5f, seedZ + 31.1f)
                val stormBias = if (settings.weather == WeatherPreset.STORM) 0.34f else 0f
                val morphology = if (settings.cloudFormation == CloudFormation.AUTO) {
                    clamp01(targetType * 0.48f + ridge * 0.25f + morphologyNoise * 0.27f + stormBias)
                } else {
                    clamp01(targetType * 0.76f + morphologyNoise * 0.24f)
                }

                val precipitationWeather = when (settings.weather) {
                    WeatherPreset.STORM -> 1.22f
                    WeatherPreset.OVERCAST -> 0.72f
                    WeatherPreset.FOG -> 0.46f
                    else -> 1f
                }
                val precipitation = clamp01(
                    requestedPrecip * precipitationWeather *
                        (0.18f + 0.88f * coverage * (0.56f * ridge + 0.44f * cells))
                )

                val heightNoise = tileableFbm2D(wu, wv, 3f, seedX + 33.8f, seedZ + 21.4f)
                val topHeight = clamp01(0.16f + 0.48f * heightNoise + 0.36f * ridge * coverage)

                out[index++] = (coverage * 255f).roundToInt().coerceIn(0, 255).toByte()
                out[index++] = (morphology * 255f).roundToInt().coerceIn(0, 255).toByte()
                out[index++] = (precipitation * 255f).roundToInt().coerceIn(0, 255).toByte()
                out[index++] = (topHeight * 255f).roundToInt().coerceIn(0, 255).toByte()
            }
        }
        return out
    }

    /**
     * Tileable thermodynamic driver field (RGBA8): R=relative humidity,
     * G=CAPE-like convective potential, B=vertical lift, A=static stability.
     * These are dimensionless weather proxies, not a full atmospheric solver.
     */
    private fun generateThermodynamicsMapBytes(
        settings: RenderSettings,
        weatherBytes: ByteArray,
        cloudType: Int
    ): ByteArray {
        val out = ByteArray(WEATHER_SIZE * WEATHER_SIZE * 4)
        val (humidityBase, capeBase, liftBase, stabilityBase) = when (settings.weather) {
            WeatherPreset.CLEAR -> floatArrayOf(0.24f, 0.16f, 0.12f, 0.80f)
            WeatherPreset.PARTLY_CLOUDY -> floatArrayOf(0.50f, 0.48f, 0.40f, 0.52f)
            WeatherPreset.OVERCAST -> floatArrayOf(0.74f, 0.30f, 0.26f, 0.68f)
            WeatherPreset.FOG -> floatArrayOf(0.86f, 0.06f, 0.05f, 0.86f)
            WeatherPreset.STORM -> floatArrayOf(0.74f, 0.64f, 0.60f, 0.30f)
        }
        val typeHumidity = when (cloudType) { 1 -> 0.03f; 2 -> -0.03f; 3 -> 0.02f; else -> 0f }
        val typeCape = when (cloudType) { 1 -> -0.08f; 2 -> -0.12f; 3 -> 0.10f; else -> 0.02f }
        val typeLift = when (cloudType) { 1 -> -0.06f; 2 -> -0.10f; 3 -> 0.12f; else -> 0.02f }
        val typeStability = when (cloudType) { 1 -> 0.08f; 2 -> 0.12f; 3 -> -0.12f; else -> -0.02f }

        var dst = 0
        for (z in 0 until WEATHER_SIZE) {
            for (x in 0 until WEATHER_SIZE) {
                val wi = (z * WEATHER_SIZE + x) * 4
                val coverage = (weatherBytes[wi].toInt() and 0xFF) / 255f
                val morphology = (weatherBytes[wi + 1].toInt() and 0xFF) / 255f
                val precipitation = (weatherBytes[wi + 2].toInt() and 0xFF) / 255f
                val top = (weatherBytes[wi + 3].toInt() and 0xFF) / 255f

                // Reuse the already-generated mesoscale fields. This keeps the second
                // map cheap to build and makes thermodynamics spatially coherent with
                // the weather cells rather than introducing an unrelated noise pattern.
                val humidity = clamp01(
                    humidityBase + typeHumidity + (coverage - 0.5f) * 0.28f +
                        (precipitation - 0.18f) * 0.12f + (morphology - 0.5f) * 0.06f
                )
                val cape = clamp01(
                    capeBase + typeCape + (morphology - 0.5f) * 0.30f +
                        (top - 0.5f) * 0.14f + (coverage - 0.5f) * 0.08f
                )
                val lift = clamp01(
                    liftBase + typeLift + (morphology - 0.5f) * 0.24f +
                        (top - 0.5f) * 0.16f + (cape - capeBase) * 0.12f
                )
                val stability = clamp01(
                    stabilityBase + typeStability + (top - 0.5f) * 0.10f -
                        (cape - capeBase) * 0.16f + (1f - lift) * 0.04f
                )

                out[dst++] = (humidity * 255f).roundToInt().coerceIn(0, 255).toByte()
                out[dst++] = (cape * 255f).roundToInt().coerceIn(0, 255).toByte()
                out[dst++] = (lift * 255f).roundToInt().coerceIn(0, 255).toByte()
                out[dst++] = (stability * 255f).roundToInt().coerceIn(0, 255).toByte()
            }
        }
        return out
    }

    /**
     * 64x16x64 macro volume. Its resolution is intentionally higher than the old
     * 32x8x32 grid so empty-space skipping and cloud-top variation do not visibly
     * quantize the ray marcher. It remains conservative: the SDF never skips close
     * to occupied cells, including thin upper wisps.
     */
    private fun generateVoxelGridBytes(weatherBytes: ByteArray, settings: RenderSettings, cloudType: Int): ByteArray {
        val total = VOXEL_X * VOXEL_Y * VOXEL_Z
        val densityGrid = FloatArray(total)
        val lightGrid = FloatArray(total)
        val sdfGrid = FloatArray(total)
        val turbulenceGrid = FloatArray(total)

        for (z in 0 until VOXEL_Z) {
            val wzCenter = ((z + 0.5f) / VOXEL_Z * WEATHER_SIZE).toInt().coerceIn(0, WEATHER_SIZE - 1)
            for (x in 0 until VOXEL_X) {
                val wxCenter = ((x + 0.5f) / VOXEL_X * WEATHER_SIZE).toInt().coerceIn(0, WEATHER_SIZE - 1)
                var maxCoverage = 0f
                var sumCoverage = 0f
                var sumType = 0f
                var sumTop = 0f
                var count = 0f

                // A small conservative dilation prevents temporal reprojection from
                // sampling just outside a cloud column while the weather field evolves.
                for (oz in -1..1) {
                    val wz = (wzCenter + oz * 2 + WEATHER_SIZE) % WEATHER_SIZE
                    for (ox in -1..1) {
                        val wx = (wxCenter + ox * 2 + WEATHER_SIZE) % WEATHER_SIZE
                        val w = (wz * WEATHER_SIZE + wx) * 4
                        val c = (weatherBytes[w].toInt() and 0xFF) / 255f
                        maxCoverage = max(maxCoverage, c)
                        sumCoverage += c
                        sumType += (weatherBytes[w + 1].toInt() and 0xFF) / 255f
                        sumTop += (weatherBytes[w + 3].toInt() and 0xFF) / 255f
                        count += 1f
                    }
                }

                val coverage = maxCoverage * 0.62f + (sumCoverage / count) * 0.38f
                val morphology = sumType / count
                val topScale = sumTop / count

                for (y in 0 until VOXEL_Y) {
                    val h = (y + 0.5f) / VOXEL_Y
                    val voxel = (z * VOXEL_Y + y) * VOXEL_X + x
                    val baseFade = smoothstep(0.015f, 0.095f, h)

                    val envelope = when (cloudType) {
                        1 -> {
                            val topFade = 1f - smoothstep(0.64f, 0.78f, h)
                            baseFade * topFade
                        }
                        2 -> {
                            smoothstep(0.20f, 0.40f, h) * (1f - smoothstep(0.84f, 0.98f, h)) * 0.34f
                        }
                        3 -> {
                            val tower = baseFade * (1f - smoothstep(0.86f, 0.98f, h))
                            val anvil = smoothstep(0.66f, 0.78f, h) *
                                (1f - smoothstep(0.91f, 1f, h)) *
                                (0.92f + 0.20f * topScale)
                            max(tower, anvil)
                        }
                        else -> {
                            val localTop = 0.48f + topScale * 0.48f
                            baseFade * (1f - smoothstep(localTop - 0.22f, localTop + 0.045f, h))
                        }
                    }

                    val anvilMoisture = if (morphology > 0.70f && h > 0.66f) {
                        0.20f * (1f - smoothstep(0.88f, 1f, h))
                    } else 0f
                    val upperCirrus = if (cloudType == 0 && h > 0.73f && settings.cloudCoverage > 0.10f) 0.045f else 0f
                    val weatherDensity = max(upperCirrus, coverage * envelope + anvilMoisture * coverage)
                    val density = clamp01(weatherDensity * settings.cloudDensity.coerceIn(0.25f, 1.6f))
                    densityGrid[voxel] = density
                    turbulenceGrid[voxel] = clamp01(0.26f + 0.74f * h * (0.48f + 0.52f * morphology))
                }
            }
        }

        // Vertical optical-depth integration approximates the amount of skylight that
        // reaches each macro voxel from above. The ray marcher adds sun-directional
        // integration at higher detail levels.
        for (z in 0 until VOXEL_Z) {
            for (x in 0 until VOXEL_X) {
                var opticalDepth = 0f
                for (y in (VOXEL_Y - 1) downTo 0) {
                    val voxel = (z * VOXEL_Y + y) * VOXEL_X + x
                    lightGrid[voxel] = exp(-opticalDepth * 1.12f).coerceIn(0f, 1f)
                    opticalDepth += densityGrid[voxel] * 0.31f
                }
            }
        }

        // Compressed conservative distance-to-cloud field; only used for safe empty
        // space skipping. A deliberately generous safety radius avoids cloud clipping.
        for (z in 0 until VOXEL_Z) {
            for (y in 0 until VOXEL_Y) {
                for (x in 0 until VOXEL_X) {
                    val voxel = (z * VOXEL_Y + y) * VOXEL_X + x
                    if (densityGrid[voxel] > 0.008f) {
                        sdfGrid[voxel] = 0f
                        continue
                    }
                    var minDistance = 3.6f
                    for (dz in -2..2) {
                        val nz = (z + dz + VOXEL_Z) % VOXEL_Z
                        for (dy in -2..2) {
                            val ny = y + dy
                            if (ny !in 0 until VOXEL_Y) continue
                            for (dx in -2..2) {
                                val nx = (x + dx + VOXEL_X) % VOXEL_X
                                val neighbor = (nz * VOXEL_Y + ny) * VOXEL_X + nx
                                if (densityGrid[neighbor] > 0.008f) {
                                    val d = sqrt((dx * dx + dy * dy + dz * dz).toFloat())
                                    minDistance = min(minDistance, d)
                                }
                            }
                        }
                    }
                    sdfGrid[voxel] = clamp01((minDistance - 1.25f) / 5.0f)
                }
            }
        }

        val out = ByteArray(total * 4)
        var byte = 0
        for (i in 0 until total) {
            out[byte++] = (densityGrid[i] * 255f).roundToInt().coerceIn(0, 255).toByte()
            out[byte++] = (sdfGrid[i] * 255f).roundToInt().coerceIn(0, 255).toByte()
            out[byte++] = (lightGrid[i] * 255f).roundToInt().coerceIn(0, 255).toByte()
            out[byte++] = (turbulenceGrid[i] * 255f).roundToInt().coerceIn(0, 255).toByte()
        }
        return out
    }

    private fun tileableWorley2D(u: Float, v: Float, cells: Int, offX: Float, offY: Float): Float {
        val px = u * cells
        val py = v * cells
        val cx = floor(px).toInt()
        val cy = floor(py).toInt()
        var minDistance = 2f
        for (dy in -1..1) {
            for (dx in -1..1) {
                val nx = ((cx + dx) % cells + cells) % cells
                val ny = ((cy + dy) % cells + cells) % cells
                val jx = hash2(nx.toFloat() + offX, ny.toFloat() + offY)
                val jy = hash2(nx.toFloat() + offX + 13.7f, ny.toFloat() + offY + 29.3f)
                val fx = (cx + dx) + jx - px
                val fy = (cy + dy) + jy - py
                minDistance = min(minDistance, sqrt(fx * fx + fy * fy))
            }
        }
        return clamp01(1f - minDistance * 0.92f)
    }

    private fun tileableFbm2D(u: Float, v: Float, period: Float, offX: Float, offY: Float): Float {
        var sum = 0f
        var amplitude = 0.5f
        var norm = 0f
        var frequency = period
        for (octave in 0 until 4) {
            sum += tileableNoise2D(u * frequency, v * frequency, frequency, offX + octave * 3.1f, offY + octave * 5.7f) * amplitude
            norm += amplitude
            amplitude *= 0.5f
            frequency *= 2f
        }
        return sum / norm
    }

    private fun tileableNoise2D(x: Float, y: Float, period: Float, offX: Float, offY: Float): Float {
        val xi = floor(x)
        val yi = floor(y)
        val xf = x - xi
        val yf = y - yi
        val ux = xf * xf * (3f - 2f * xf)
        val uy = yf * yf * (3f - 2f * yf)
        val x0 = ((xi % period) + period) % period
        val x1 = (((xi + 1f) % period) + period) % period
        val y0 = ((yi % period) + period) % period
        val y1 = (((yi + 1f) % period) + period) % period
        val n00 = hash2(x0 + offX, y0 + offY)
        val n10 = hash2(x1 + offX, y0 + offY)
        val n01 = hash2(x0 + offX, y1 + offY)
        val n11 = hash2(x1 + offX, y1 + offY)
        val nx0 = n00 + (n10 - n00) * ux
        val nx1 = n01 + (n11 - n01) * ux
        return nx0 + (nx1 - nx0) * uy
    }

    private fun hash2(x: Float, y: Float): Float = fract(sin(x * 127.1f + y * 311.7f) * 43758.5453123f)
    private fun smoothstep(edge0: Float, edge1: Float, value: Float): Float {
        val t = clamp01((value - edge0) / max(edge1 - edge0, 1e-5f))
        return t * t * (3f - 2f * t)
    }
    private fun clamp01(value: Float): Float = value.coerceIn(0f, 1f)
    private fun fract(value: Float): Float = value - floor(value)
}
