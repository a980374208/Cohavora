// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import org.json.JSONArray
import org.json.JSONObject

/** Test-only wire builder/decoder used by unit tests to drive NativeRemoteControlSession via JNI. */
internal object RemoteControlWireTestCodec {
    const val PROTOCOL_VERSION = 2
    const val REQUEST_MS = 15_000L

    enum class Kind(val code: Int) {
        Request(0),
        Grant(1),
        Ready(2),
        Input(3),
        Ping(4),
        Pong(5),
        End(6),
        Deny(7),
        Pause(8),
        Resume(9),
        InputState(10);

        companion object {
            fun fromCode(code: Int): Kind? = entries.firstOrNull { it.code == code }
        }
    }

    enum class InputKind(val code: Int) {
        Move(0),
        Button(1),
        Wheel(2),
        Key(3);

        companion object {
            fun fromCode(code: Int): InputKind? = entries.firstOrNull { it.code == code }
        }
    }

    data class RemoteControlInput(
        val kind: InputKind = InputKind.Move,
        val x: Int = 0,
        val y: Int = 0,
        val code: Int = 0,
        val down: Boolean = false,
        val extended: Boolean = false
    )

    data class RemoteControlMessage(
        val kind: Kind = Kind.Request,
        val request: String,
        val grant: String = "",
        val track: String,
        val share: String = "",
        val epoch: Long = 0L,
        val sequence: Long = 0L,
        val challenge: Long = 0L,
        val width: Int = 0,
        val height: Int = 0,
        val inputEpoch: Long = 0L,
        val paused: Boolean = true,
        val input: RemoteControlInput = RemoteControlInput(InputKind.Move)
    )

    fun encode(m: RemoteControlMessage): String {
        val obj = JSONObject()
            .put("v", PROTOCOL_VERSION)
            .put("k", m.kind.code)
            .put("r", m.request)
            .put("g", m.grant)
            .put("t", m.track)
            .put("s", m.share)
            .put("e", m.epoch)
            .put("q", m.sequence)
            .put("c", m.challenge)
            .put("w", m.width)
            .put("h", m.height)
            .put("a", m.inputEpoch)
            .put("p", m.paused)
        if (m.kind == Kind.Input) {
            obj.put(
                "i",
                JSONArray()
                    .put(m.input.kind.code)
                    .put(m.input.x)
                    .put(m.input.y)
                    .put(m.input.code)
                    .put(m.input.down)
                    .put(m.input.extended)
            )
        }
        return obj.toString()
    }

    fun decode(wire: String): RemoteControlMessage? {
        val obj = runCatching { JSONObject(wire) }.getOrNull() ?: return null
        val kind = Kind.fromCode(obj.optInt("k", -1)) ?: return null
        val inputArr = if (kind == Kind.Input) obj.optJSONArray("i") else null
        val input = if (inputArr != null && inputArr.length() == 6) {
            val ik = InputKind.fromCode(inputArr.getInt(0)) ?: return null
            RemoteControlInput(
                kind = ik,
                x = inputArr.getInt(1),
                y = inputArr.getInt(2),
                code = inputArr.getInt(3),
                down = inputArr.getBoolean(4),
                extended = inputArr.getBoolean(5)
            )
        } else {
            RemoteControlInput(InputKind.Move)
        }
        return RemoteControlMessage(
            kind = kind,
            request = obj.optString("r"),
            grant = obj.optString("g"),
            track = obj.optString("t"),
            share = obj.optString("s"),
            epoch = obj.optLong("e"),
            sequence = obj.optLong("q"),
            challenge = obj.optLong("c"),
            width = obj.optInt("w"),
            height = obj.optInt("h"),
            inputEpoch = obj.optLong("a"),
            paused = obj.optBoolean("p"),
            input = input
        )
    }
}
