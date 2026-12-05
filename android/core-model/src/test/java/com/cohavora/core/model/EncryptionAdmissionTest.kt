// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Test

class EncryptionAdmissionTest {
    @Test fun requiredDominatesPreferences() {
        for (preference in listOf(null, false, true)) {
            for (default in listOf(false, true)) {
                assertEquals(EncryptionAdmission.Encrypted, decideEncryptionAdmission(true, preference, default, true))
                assertEquals(EncryptionAdmission.MissingKey, decideEncryptionAdmission(true, preference, default, false))
            }
        }
    }

    @Test fun unknownCannotAdmitPlaintext() {
        assertEquals(EncryptionAdmission.UnknownPolicy, decideEncryptionAdmission(null, false, false, true))
        assertEquals(EncryptionAdmission.MissingKey, decideEncryptionAdmission(null, true, false, false))
        assertEquals(EncryptionAdmission.Encrypted, decideEncryptionAdmission(null, true, false, true))
        assertEquals(true, mergeEncryptionRequirement(true, false))
        assertEquals(true, mergeEncryptionRequirement(false, true))
        assertEquals(null, mergeEncryptionRequirement(null, null))
    }

    @Test fun optionalUsesOverrideThenDefault() {
        assertEquals(EncryptionAdmission.Plaintext, decideEncryptionAdmission(false, false, true, false))
        assertEquals(EncryptionAdmission.MissingKey, decideEncryptionAdmission(false, null, true, false))
        assertEquals(EncryptionAdmission.Encrypted, decideEncryptionAdmission(false, true, false, true))
        assertEquals(EncryptionAdmission.Plaintext, decideEncryptionAdmission(false, null, false, true))
    }
}
