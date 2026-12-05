// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.graphics.Matrix
import android.hardware.display.DisplayManager
import android.view.Display
import android.view.Surface
import android.view.View
import com.cohavora.core.model.CameraPreviewGeometry
import kotlin.math.min

/**
 * Pure-JVM testable affine transform specification for TextureView preview:
 * scales by (scaleX, scaleY) around the view center (pivotX, pivotY),
 * rotates by rotationDeg, and finally applies horizontal mirroring via (postScaleX, postScaleY).
 */
data class CameraPreviewTransformSpec(
    val scaleX: Float,
    val scaleY: Float,
    val rotationDeg: Float,
    val postScaleX: Float,
    val postScaleY: Float,
    val pivotX: Float,
    val pivotY: Float
)

object CameraPreviewTransformMath {

    fun computeTransformSpec(
        viewWidth: Int,
        viewHeight: Int,
        bufferWidth: Int,
        bufferHeight: Int,
        displayRotationDeg: Int,
        sensorOrientationDeg: Int,
        frontCamera: Boolean,
        mirrorHorizontal: Boolean
    ): CameraPreviewTransformSpec {
        val pivotX = if (viewWidth > 0) viewWidth / 2f else 0f
        val pivotY = if (viewHeight > 0) viewHeight / 2f else 0f
        if (viewWidth <= 0 || viewHeight <= 0 || bufferWidth <= 0 || bufferHeight <= 0) {
            return CameraPreviewTransformSpec(
                scaleX = 1f,
                scaleY = 1f,
                rotationDeg = 0f,
                postScaleX = 1f,
                postScaleY = 1f,
                pivotX = pivotX,
                pivotY = pivotY
            )
        }

        val vw = viewWidth.toFloat()
        val vh = viewHeight.toFloat()
        val normSensor = ((sensorOrientationDeg % 360) + 360) % 360
        val normDisplay = ((displayRotationDeg % 360) + 360) % 360
        val sensorSwaps = normSensor == 90 || normSensor == 270
        val baseW = (if (sensorSwaps) bufferHeight else bufferWidth).toFloat()
        val baseH = (if (sensorSwaps) bufferWidth else bufferHeight).toFloat()

        val scaleX: Float
        val scaleY: Float
        val rotateDeg: Float
        if (normDisplay == 90 || normDisplay == 270) {
            rotateDeg = if (normDisplay == 90) -90f else 90f
            val rotW = baseH
            val rotH = baseW
            val fit = min(vw / rotW, vh / rotH)
            val dispW = rotW * fit
            val dispH = rotH * fit
            scaleX = dispH / vw
            scaleY = dispW / vh
        } else {
            val fit = min(vw / baseW, vh / baseH)
            val dispW = baseW * fit
            val dispH = baseH * fit
            scaleX = dispW / vw
            scaleY = dispH / vh
            rotateDeg = if (normDisplay == 180) 180f else 0f
        }

        val postScaleX = if (frontCamera && !mirrorHorizontal) -1f else 1f
        return CameraPreviewTransformSpec(
            scaleX = scaleX,
            scaleY = scaleY,
            rotationDeg = rotateDeg,
            postScaleX = postScaleX,
            postScaleY = 1f,
            pivotX = pivotX,
            pivotY = pivotY
        )
    }

    fun computeTransformSpec(
        viewWidth: Int,
        viewHeight: Int,
        geometry: CameraPreviewGeometry,
        displayRotationDeg: Int,
        mirrorHorizontal: Boolean
    ): CameraPreviewTransformSpec = computeTransformSpec(
        viewWidth = viewWidth,
        viewHeight = viewHeight,
        bufferWidth = geometry.bufferWidth,
        bufferHeight = geometry.bufferHeight,
        displayRotationDeg = displayRotationDeg,
        sensorOrientationDeg = geometry.sensorOrientationDeg,
        frontCamera = geometry.frontCamera,
        mirrorHorizontal = mirrorHorizontal
    )

    fun toMatrix(spec: CameraPreviewTransformSpec): Matrix = Matrix().apply {
        setScale(spec.scaleX, spec.scaleY, spec.pivotX, spec.pivotY)
        if (spec.rotationDeg != 0f) {
            postRotate(spec.rotationDeg, spec.pivotX, spec.pivotY)
        }
        if (spec.postScaleX != 1f || spec.postScaleY != 1f) {
            postScale(spec.postScaleX, spec.postScaleY, spec.pivotX, spec.pivotY)
        }
    }

    fun computeTransformMatrix(
        viewWidth: Int,
        viewHeight: Int,
        bufferWidth: Int,
        bufferHeight: Int,
        displayRotationDeg: Int,
        sensorOrientationDeg: Int,
        frontCamera: Boolean,
        mirrorHorizontal: Boolean
    ): Matrix = toMatrix(
        computeTransformSpec(
            viewWidth = viewWidth,
            viewHeight = viewHeight,
            bufferWidth = bufferWidth,
            bufferHeight = bufferHeight,
            displayRotationDeg = displayRotationDeg,
            sensorOrientationDeg = sensorOrientationDeg,
            frontCamera = frontCamera,
            mirrorHorizontal = mirrorHorizontal
        )
    )

    fun computeTransformMatrix(
        viewWidth: Int,
        viewHeight: Int,
        geometry: CameraPreviewGeometry,
        displayRotationDeg: Int,
        mirrorHorizontal: Boolean
    ): Matrix = toMatrix(
        computeTransformSpec(
            viewWidth = viewWidth,
            viewHeight = viewHeight,
            geometry = geometry,
            displayRotationDeg = displayRotationDeg,
            mirrorHorizontal = mirrorHorizontal
        )
    )

    fun surfaceRotationToDegrees(surfaceRotation: Int?): Int = when (surfaceRotation) {
        Surface.ROTATION_90 -> 90
        Surface.ROTATION_180 -> 180
        Surface.ROTATION_270 -> 270
        else -> 0
    }

    fun resolveDisplayRotationDegrees(context: Context, view: View? = null): Int {
        val viewRotation = runCatching { view?.display?.rotation }.getOrNull()
        if (viewRotation != null) {
            return surfaceRotationToDegrees(viewRotation)
        }
        val dm = runCatching {
            context.applicationContext.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager
        }.getOrNull()
        val defaultRot = runCatching { dm?.getDisplay(Display.DEFAULT_DISPLAY)?.rotation }.getOrNull()
        return surfaceRotationToDegrees(defaultRot)
    }
}
