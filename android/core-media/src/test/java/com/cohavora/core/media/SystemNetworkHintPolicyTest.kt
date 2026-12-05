// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.SystemNetworkHint
import org.junit.Assert.assertEquals
import org.junit.Test

class SystemNetworkHintPolicyTest {
    @Test
    fun reportsOnlyChangesAndKeepsRoomRecoveryOutOfThePolicy() {
        val unknown = NetworkPresence.Unknown
        val present = NetworkPresence.Present
        val missing = NetworkPresence.Missing
        assertEquals(SystemNetworkHint.None, classifySystemNetworkHint(unknown, present, false))
        assertEquals(SystemNetworkHint.None, classifySystemNetworkHint(present, present, false))
        assertEquals(SystemNetworkHint.Changed, classifySystemNetworkHint(present, present, true))
        assertEquals(SystemNetworkHint.Missing, classifySystemNetworkHint(present, missing, true))
        assertEquals(SystemNetworkHint.None, classifySystemNetworkHint(missing, missing, false))
        assertEquals(SystemNetworkHint.AvailableAgain, classifySystemNetworkHint(missing, present, true))
        assertEquals(SystemNetworkHint.None, classifySystemNetworkHint(present, unknown, false))
    }
}
