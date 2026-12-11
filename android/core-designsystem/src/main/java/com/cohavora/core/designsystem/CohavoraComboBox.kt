// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp

@Composable
fun <T> CohavoraComboBox(
    options: List<Pair<T, String>>,
    selected: T,
    onSelect: (T) -> Unit,
    modifier: Modifier = Modifier,
    optionTag: ((T) -> String)? = null,
    enabled: Boolean = true,
) {
    val palette = CohavoraThemeTokens.palette
    var expanded by remember { mutableStateOf(false) }
    Box(modifier) {
        Surface(
            modifier = Modifier.fillMaxWidth().clickable(enabled = enabled, role = Role.Button) { expanded = true },
            shape = RoundedCornerShape(12.dp),
            color = palette.surfaceAlt,
            border = BorderStroke(1.dp, if (expanded) palette.accent else palette.border),
        ) {
            Row(
                modifier = Modifier.heightIn(min = 48.dp).padding(horizontal = 12.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(options.firstOrNull { it.first == selected }?.second.orEmpty(),
                    Modifier.weight(1f), color = palette.text)
                Text(if (expanded) "▴" else "▾", color = palette.textSub)
            }
        }
        DropdownMenu(expanded = expanded && enabled, onDismissRequest = { expanded = false }) {
            options.forEach { (value, label) ->
                val checked = value == selected
                DropdownMenuItem(
                    text = { Text(label, color = palette.text) },
                    trailingIcon = { if (checked) Text("✓", color = palette.accent) },
                    modifier = Modifier.semantics { this.selected = checked }
                        .let { if (optionTag == null) it else it.testTag(optionTag(value)) },
                    onClick = {
                        expanded = false
                        onSelect(value)
                    },
                )
            }
        }
    }
}

@Composable
fun CohavoraPresetComboBox(
    options: List<Pair<String, String>>,
    value: String,
    customLabel: String,
    onSelect: (String) -> Unit,
    customContent: @Composable () -> Unit,
) {
    var editingCustom by rememberSaveable { mutableStateOf(false) }
    val selectedPreset = options.firstOrNull { (key) -> key.equals(value.trim(), ignoreCase = true) }?.first
    val showCustom = editingCustom || selectedPreset == null
    val entries: List<Pair<String?, String>> = options + (null to customLabel)
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        CohavoraComboBox(
            options = entries,
            selected = if (showCustom) null else selectedPreset,
            onSelect = { key ->
                editingCustom = key == null
                if (key != null) onSelect(key)
            },
        )
        if (showCustom) customContent()
    }
}
