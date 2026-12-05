// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.CameraPreviewGeometry
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin

class CameraPreviewTransformMathTest {

    private data class ViewportCase(
        val label: String,
        val width: Int,
        val height: Int
    )

    private fun transformCorner(
        spec: CameraPreviewTransformSpec,
        x: Float,
        y: Float
    ): Pair<Double, Double> {
        val dx = (x - spec.pivotX).toDouble() * spec.scaleX.toDouble()
        val dy = (y - spec.pivotY).toDouble() * spec.scaleY.toDouble()
        val rad = spec.rotationDeg.toDouble() * PI / 180.0
        val cosA = cos(rad)
        val sinA = sin(rad)
        val rx = dx * cosA - dy * sinA
        val ry = dx * sinA + dy * cosA
        val fx = spec.pivotX.toDouble() + rx * spec.postScaleX.toDouble()
        val fy = spec.pivotY.toDouble() + ry * spec.postScaleY.toDouble()
        return fx to fy
    }

    @Test
    fun allFourOrientationsMaintainExactAspectRatioWithoutOverflowAcrossViewports() {
        val viewports = listOf(
            ViewportCase("portrait-fullscreen", 1080, 2400),
            ViewportCase("landscape-fullscreen", 2400, 1080),
            ViewportCase("portrait-pip", 276, 372),
            ViewportCase("landscape-pip", 408, 240),
            ViewportCase("grid-2x2", 540, 900)
        )
        val sensorConfigs = listOf(
            Triple(1280, 720, 270) to true,
            Triple(1280, 720, 90) to false,
            Triple(1920, 1080, 0) to false
        )
        val rotations = listOf(0, 90, 180, 270)

        for (viewport in viewports) {
            for ((dims, frontCamera) in sensorConfigs) {
                val (bufW, bufH, sensorDeg) = dims
                val sensorSwaps = sensorDeg == 90 || sensorDeg == 270
                val baseW = if (sensorSwaps) bufH else bufW
                val baseH = if (sensorSwaps) bufW else bufH

                for (displayRot in rotations) {
                    for (mirror in listOf(false, true)) {
                        val geometry = CameraPreviewGeometry(
                            bufferWidth = bufW,
                            bufferHeight = bufH,
                            sensorOrientationDeg = sensorDeg,
                            frontCamera = frontCamera
                        )
                        val spec = CameraPreviewTransformMath.computeTransformSpec(
                            viewWidth = viewport.width,
                            viewHeight = viewport.height,
                            geometry = geometry,
                            displayRotationDeg = displayRot,
                            mirrorHorizontal = mirror
                        )
                        val vw = viewport.width.toFloat()
                        val vh = viewport.height.toFloat()
                        val corners = listOf(
                            0f to 0f,
                            vw to 0f,
                            0f to vh,
                            vw to vh
                        ).map { (cx, cy) -> transformCorner(spec, cx, cy) }

                        val minX = corners.minOf { it.first }
                        val maxX = corners.maxOf { it.first }
                        val minY = corners.minOf { it.second }
                        val maxY = corners.maxOf { it.second }

                        val tag = "${viewport.label} buf=${bufW}x$bufH sensor=$sensorDeg rot=$displayRot front=$frontCamera mirror=$mirror"
                        assertTrue("$tag minX=$minX < 0", minX >= -1e-4)
                        assertTrue("$tag maxX=$maxX > $vw", maxX <= vw + 1e-4)
                        assertTrue("$tag minY=$minY < 0", minY >= -1e-4)
                        assertTrue("$tag maxY=$maxY > $vh", maxY <= vh + 1e-4)

                        val renderedW = maxX - minX
                        val renderedH = maxY - minY
                        val expectedAspect = if (displayRot == 90 || displayRot == 270) {
                            baseH.toDouble() / baseW.toDouble()
                        } else {
                            baseW.toDouble() / baseH.toDouble()
                        }
                        val actualAspect = renderedW / renderedH
                        assertTrue(
                            "$tag aspect mismatch actual=$actualAspect expected=$expectedAspect",
                            abs(actualAspect - expectedAspect) < 1e-4
                        )
                        val fitsWidth = abs(renderedW - vw) < 1e-3
                        val fitsHeight = abs(renderedH - vh) < 1e-3
                        assertTrue("$tag neither width nor height touches bounds", fitsWidth || fitsHeight)
                    }
                }
            }
        }
    }

    @Test
    fun mirrorAndOrientationPolarityFollowCamera2HalSemantics() {
        // Front camera is horizontally mirrored by HAL by default: mirror on -> postScaleX=1f, mirror off -> postScaleX=-1f
        val frontMirrorOn = CameraPreviewTransformMath.computeTransformSpec(
            viewWidth = 1080,
            viewHeight = 2400,
            bufferWidth = 1280,
            bufferHeight = 720,
            displayRotationDeg = 0,
            sensorOrientationDeg = 270,
            frontCamera = true,
            mirrorHorizontal = true
        )
        assertEquals(1f, frontMirrorOn.postScaleX, 1e-6f)
        assertEquals(0f, frontMirrorOn.rotationDeg, 1e-6f)

        val frontMirrorOff = CameraPreviewTransformMath.computeTransformSpec(
            viewWidth = 1080,
            viewHeight = 2400,
            bufferWidth = 1280,
            bufferHeight = 720,
            displayRotationDeg = 90,
            sensorOrientationDeg = 270,
            frontCamera = true,
            mirrorHorizontal = false
        )
        assertEquals(-1f, frontMirrorOff.postScaleX, 1e-6f)
        assertEquals(-90f, frontMirrorOff.rotationDeg, 1e-6f)

        // Rear camera keeps postScaleX=1f regardless of mirrorHorizontal
        for (mirror in listOf(false, true)) {
            val backSpec = CameraPreviewTransformMath.computeTransformSpec(
                viewWidth = 2400,
                viewHeight = 1080,
                bufferWidth = 1280,
                bufferHeight = 720,
                displayRotationDeg = 270,
                sensorOrientationDeg = 90,
                frontCamera = false,
                mirrorHorizontal = mirror
            )
            assertEquals(1f, backSpec.postScaleX, 1e-6f)
            assertEquals(90f, backSpec.rotationDeg, 1e-6f)
        }

        // 180-degree upside-down portrait rotation angle and zero-size safety fallback
        val upsideDown = CameraPreviewTransformMath.computeTransformSpec(
            viewWidth = 540,
            viewHeight = 900,
            bufferWidth = 1280,
            bufferHeight = 720,
            displayRotationDeg = 180,
            sensorOrientationDeg = 270,
            frontCamera = true,
            mirrorHorizontal = true
        )
        assertEquals(180f, upsideDown.rotationDeg, 1e-6f)

        val invalidSize = CameraPreviewTransformMath.computeTransformSpec(
            viewWidth = 0,
            viewHeight = 0,
            bufferWidth = 1280,
            bufferHeight = 720,
            displayRotationDeg = 90,
            sensorOrientationDeg = 270,
            frontCamera = true,
            mirrorHorizontal = false
        )
        assertEquals(1f, invalidSize.scaleX, 1e-6f)
        assertEquals(1f, invalidSize.scaleY, 1e-6f)
        assertEquals(0f, invalidSize.rotationDeg, 1e-6f)
        assertEquals(1f, invalidSize.postScaleX, 1e-6f)
    }
}
