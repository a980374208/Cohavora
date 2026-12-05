// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AnnotationSyncAction
import com.cohavora.core.model.AnnotationSyncMessage
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/**
 * In-process unified annotation state and synchronization bus:
 * provides bidirectional real-time sharing across in-app AnnotationScreen, cross-app floating OverlayAnnotationService, and MeetingRoomEngine DataChannel.
 */
object AnnotationSyncBus {
    private val lock = Any()

    @Volatile
    private var outboundSender: ((AnnotationSyncMessage) -> Unit)? = null

    private val mutableStrokes = MutableStateFlow<List<WhiteboardStrokeUi>>(emptyList())
    val strokes: StateFlow<List<WhiteboardStrokeUi>> = mutableStrokes.asStateFlow()

    private val mutableOverlayRunning = MutableStateFlow(false)
    val overlayRunning: StateFlow<Boolean> = mutableOverlayRunning.asStateFlow()

    private val mutableOverlayPassthrough = MutableStateFlow(true)
    val overlayPassthrough: StateFlow<Boolean> = mutableOverlayPassthrough.asStateFlow()

    private val mutableCaptureDataOnly = MutableStateFlow(false)
    val captureDataOnly: StateFlow<Boolean> = mutableCaptureDataOnly.asStateFlow()
    internal fun setCaptureDataOnly(enabled: Boolean) {
        if (mutableCaptureDataOnly.value == enabled) return
        resetToDefaultForMeeting(clearStrokes = true)
        mutableCaptureDataOnly.value = enabled
    }

    private val mutableLaserPoint = MutableStateFlow<NormalizedPoint?>(null)
    val laserPoint: StateFlow<NormalizedPoint?> = mutableLaserPoint.asStateFlow()
    private val mutableCaptureStrokes = MutableStateFlow<List<WhiteboardStrokeUi>>(emptyList())
    val captureStrokes: StateFlow<List<WhiteboardStrokeUi>> = mutableCaptureStrokes.asStateFlow()
    private val mutableCaptureLaser = MutableStateFlow<NormalizedPoint?>(null)
    val captureLaser: StateFlow<NormalizedPoint?> = mutableCaptureLaser.asStateFlow()
    private val strokeAuthors = mutableMapOf<String, String>()
    private var laserAuthor: String? = null

    fun setOutboundSender(sender: ((AnnotationSyncMessage) -> Unit)?) {
        synchronized(lock) {
            outboundSender = sender
        }
    }

    fun setOverlayRunning(running: Boolean) {
        mutableOverlayRunning.value = running
    }

    fun setOverlayPassthrough(passthrough: Boolean) {
        mutableOverlayPassthrough.value = passthrough
    }

    fun resetToDefaultForMeeting(clearStrokes: Boolean) {
        synchronized(lock) {
            mutableLaserPoint.value = null
            mutableCaptureLaser.value = null
            laserAuthor = null
            mutableOverlayPassthrough.value = true
            if (clearStrokes) {
                mutableStrokes.value = emptyList()
                mutableCaptureStrokes.value = emptyList()
                strokeAuthors.clear()
            }
        }
    }

    fun addLocalStroke(stroke: WhiteboardStrokeUi, fromCaptureOverlay: Boolean = false) {
        if (stroke.tool == WhiteboardTool.Laser) {
            val pt = stroke.points.lastOrNull() ?: stroke.end ?: stroke.start
            emitLocalLaser(pt, fromCaptureOverlay)
            return
        }
        synchronized(lock) {
            if (mutableStrokes.value.any { it.id == stroke.id } || mutableStrokes.value.size >= 2048) return
            mutableStrokes.value = mutableStrokes.value + stroke
            if (fromCaptureOverlay) mutableCaptureStrokes.value = mutableCaptureStrokes.value + stroke
        }
        outboundSender?.invoke(
            AnnotationSyncMessage(
                action = AnnotationSyncAction.Add,
                stroke = stroke,
                inVideo = fromCaptureOverlay
            )
        )
    }

    fun emitLocalLaser(point: NormalizedPoint?, fromCaptureOverlay: Boolean = false) {
        synchronized(lock) {
            if (fromCaptureOverlay) mutableCaptureLaser.value = point
            if (point != null || laserAuthor == null) {
                laserAuthor = null
                mutableLaserPoint.value = point
            }
        }
        outboundSender?.invoke(
            AnnotationSyncMessage(
                action = AnnotationSyncAction.Laser,
                laserPoint = point,
                inVideo = fromCaptureOverlay
            )
        )
    }

    fun undoLocal() {
        val captured = synchronized(lock) {
            val index = mutableStrokes.value.indexOfLast { it.id !in strokeAuthors }
            if (index < 0) return
            val id = mutableStrokes.value[index].id
            val inCapture = mutableCaptureStrokes.value.any { it.id == id }
            mutableStrokes.value = mutableStrokes.value.toMutableList().apply { removeAt(index) }
            if (inCapture) mutableCaptureStrokes.value = mutableCaptureStrokes.value.filterNot { it.id == id }
            inCapture
        }
        outboundSender?.invoke(AnnotationSyncMessage(action = AnnotationSyncAction.Undo, inVideo = captured))
    }

    fun clearLocal() {
        synchronized(lock) {
            if (laserAuthor == null) mutableLaserPoint.value = null
            mutableCaptureLaser.value = null
            mutableCaptureStrokes.value = emptyList()
            mutableStrokes.value = mutableStrokes.value.filter { it.id in strokeAuthors }
        }
        outboundSender?.invoke(AnnotationSyncMessage(action = AnnotationSyncAction.Clear))
    }

    fun applyRemoteMessage(msg: AnnotationSyncMessage) {
        if (msg.revision > 0) {
            synchronized(lock) {
                val author = msg.senderIdentity
                when (msg.action) {
                    AnnotationSyncAction.Add -> {
                        val stroke = msg.stroke ?: return
                        if (mutableStrokes.value.none { it.id == stroke.id } &&
                            strokeAuthors.values.count { it == author } < 128 && strokeAuthors.size < 2048) {
                            strokeAuthors[stroke.id] = author
                            mutableStrokes.value = mutableStrokes.value + stroke
                        }
                    }
                    AnnotationSyncAction.Undo -> {
                        val id = mutableStrokes.value.lastOrNull { strokeAuthors[it.id] == author }?.id ?: return
                        strokeAuthors.remove(id)
                        mutableStrokes.value = mutableStrokes.value.filterNot { it.id == id }
                    }
                    AnnotationSyncAction.Clear -> {
                        mutableStrokes.value = mutableStrokes.value.filterNot { strokeAuthors[it.id] == author }
                        strokeAuthors.entries.removeAll { it.value == author }
                        if (laserAuthor == author) {
                            mutableLaserPoint.value = null
                            laserAuthor = null
                        }
                    }
                    AnnotationSyncAction.Laser -> {
                        if (msg.laserPoint == null && laserAuthor != author) return
                        laserAuthor = if (msg.laserPoint == null) null else author
                        mutableLaserPoint.value = msg.laserPoint
                    }
                }
            }
            return
        }
        when (msg.action) {
            AnnotationSyncAction.Add -> {
                val stroke = msg.stroke ?: return
                mutableStrokes.update { cur ->
                    if (cur.any { it.id == stroke.id }) cur else cur + stroke
                }
            }
            AnnotationSyncAction.Undo -> {
                mutableStrokes.update { cur -> if (cur.isEmpty()) cur else cur.dropLast(1) }
            }
            AnnotationSyncAction.Clear -> {
                mutableLaserPoint.value = null
                mutableStrokes.value = emptyList()
            }
            AnnotationSyncAction.Laser -> {
                mutableLaserPoint.value = msg.laserPoint
            }
        }
    }

}
