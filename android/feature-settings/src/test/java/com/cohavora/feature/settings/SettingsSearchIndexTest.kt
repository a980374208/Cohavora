// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.settings

import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SettingsSearchIndexTest {

    private fun forEachAppLanguage(block: (AppLanguage) -> Unit) {
        listOf(AppLanguage.English, AppLanguage.Chinese).forEach { language ->
            AppLocale.withLanguageForTest(language) {
                block(language)
            }
        }
    }

    @Test
    fun catalogHasFullCoverageAndUniqueIds() {
        forEachAppLanguage { language ->
            val entries = SettingsSearchIndex.entries
            assertTrue("Expected at least 20 search entries", entries.size >= 20)
            assertEquals(entries.size, entries.map { it.id }.toSet().size)
            entries.forEach { entry ->
                assertTrue(entry.id.isNotBlank())
                assertTrue(entry.title.isNotBlank())
                assertTrue(entry.subtitle.isNotBlank())
                assertTrue(entry.keywords.isNotEmpty())
                if (language == AppLanguage.English) {
                    val hanRegex = Regex("[\\u4e00-\\u9fff]")
                    assertFalse("English entry '${entry.id}' title contains Han", hanRegex.containsMatchIn(entry.title))
                    assertFalse("English entry '${entry.id}' subtitle contains Han", hanRegex.containsMatchIn(entry.subtitle))
                    assertFalse("English entry '${entry.id}' path contains Han", hanRegex.containsMatchIn(entry.categoryPath))
                }
            }

            val coveredPages = entries.map { it.page }.toSet()
            assertEquals(SettingsPage.entries.toSet(), coveredPages)
            assertEquals(AvSubTab.entries.toSet(), entries.mapNotNull { it.avSubTab }.toSet())
            assertEquals(
                ShareSecuritySubTab.entries.toSet(),
                entries.mapNotNull { it.shareSecuritySubTab }.toSet()
            )
            assertEquals(AiSubTab.entries.toSet(), entries.mapNotNull { it.aiSubTab }.toSet())
            assertEquals(AboutSubTab.entries.toSet(), entries.mapNotNull { it.aboutSubTab }.toSet())
        }
    }

    @Test
    fun blankQueryReturnsEmpty() {
        forEachAppLanguage {
            assertTrue(SettingsSearchIndex.search("").isEmpty())
            assertTrue(SettingsSearchIndex.search("   \u3000  ").isEmpty())
        }
    }

    @Test
    fun chineseSingleAndAliasQueriesResolveExpectedTargets() {
        forEachAppLanguage {
            val micResults = SettingsSearchIndex.search("麦克风")
            assertTrue(micResults.any { it.id == "auto_mic" && it.page == SettingsPage.General })
            assertTrue(micResults.any { it.id == "mic_test" && it.avSubTab == AvSubTab.Audio })

            val themeResults = SettingsSearchIndex.search("主题")
            assertEquals("appearance_mode", themeResults.first().id)

            val profileResults = SettingsSearchIndex.search("昵称")
            assertEquals("profile_edit", profileResults.first().id)
            assertTrue(profileResults.first().opensProfileSheet)

            val fetchModelsResults = SettingsSearchIndex.search("获取模型")
            assertEquals("ai_model", fetchModelsResults.first().id)
            assertEquals(SettingsPage.AiAssistant, fetchModelsResults.first().page)
            assertEquals(AiSubTab.Config, fetchModelsResults.first().aiSubTab)
        }
    }

    @Test
    fun englishAliasesResolveAcrossCategories() {
        forEachAppLanguage {
            val e2eeResults = SettingsSearchIndex.search("e2ee")
            assertTrue(e2eeResults.isNotEmpty())
            assertTrue(e2eeResults.all { it.page == SettingsPage.ShareSecurity && it.shareSecuritySubTab == ShareSecuritySubTab.E2ee })

            val codecResults = SettingsSearchIndex.search("H264")
            assertEquals("video_codec", codecResults.first().id)

            val btResults = SettingsSearchIndex.search("bluetooth")
            assertEquals("audio_route", btResults.first().id)

            val updateResults = SettingsSearchIndex.search("upgrade")
            assertEquals("app_update", updateResults.first().id)
            assertEquals(AboutSubTab.Update, updateResults.first().aboutSubTab)
        }
    }

    @Test
    fun multiWordSpaceSeparatedMatchingRequiresAllTokens() {
        forEachAppLanguage {
            val aiModel = SettingsSearchIndex.search("ai model")
            assertTrue(aiModel.isNotEmpty())
            assertEquals("ai_model", aiModel.first().id)

            val mixedFullWidthSpace = SettingsSearchIndex.search("AI\u3000  模型")
            assertTrue(mixedFullWidthSpace.isNotEmpty())
            assertEquals("ai_model", mixedFullWidthSpace.first().id)

            val e2eeKey = SettingsSearchIndex.search("e2ee 密钥")
            assertTrue(e2eeKey.isNotEmpty())
            assertEquals("e2ee_key", e2eeKey.first().id)

            val e2eeStatus = SettingsSearchIndex.search("e2ee 状态")
            assertEquals(listOf("e2ee_status"), e2eeStatus.map { it.id })

            val shareFloating = SettingsSearchIndex.search("共享 悬浮")
            assertEquals(listOf("share_floating_bar"), shareFloating.map { it.id })

            val exportDiag = SettingsSearchIndex.search("诊断 导出")
            assertEquals("export_diag", exportDiag.first().id)
            assertEquals(AboutSubTab.Diagnostics, exportDiag.first().aboutSubTab)

            assertTrue(SettingsSearchIndex.search("ai 不存在的词条xyz").isEmpty())
        }
    }

    @Test
    fun hotKeywordsAlwaysYieldMatchesAndFrozenContractEnumsMatch() {
        forEachAppLanguage {
            assertTrue(SettingsSearchIndex.hotKeywords.isNotEmpty())
            SettingsSearchIndex.hotKeywords.forEach { keyword ->
                val hits = SettingsSearchIndex.search(keyword)
                assertFalse("Hot keyword '$keyword' returned no results", hits.isEmpty())
            }

            val navReq = SettingsNavRequest(
                page = SettingsPage.AiAssistant,
                aiSubTab = AiSubTab.Config,
                nonce = 42L
            )
            assertEquals(SettingsPage.AiAssistant, navReq.page)
            assertEquals(AiSubTab.Config, navReq.aiSubTab)
            assertEquals(42L, navReq.nonce)
            assertNotNull(SettingsSearchIndex.entryById("ai_endpoint"))
        }
    }

    @Test
    fun languageSettingSearchResolvesInBothLanguages() {
        forEachAppLanguage {
            val enQueryHits = SettingsSearchIndex.search("language")
            assertTrue(enQueryHits.isNotEmpty())
            assertEquals("app_language", enQueryHits.first().id)
            assertEquals(SettingsPage.General, enQueryHits.first().page)

            val zhQueryHits = SettingsSearchIndex.search("语言")
            assertTrue(zhQueryHits.isNotEmpty())
            assertEquals("app_language", zhQueryHits.first().id)
            assertEquals(SettingsPage.General, zhQueryHits.first().page)
        }
    }

    @Test
    fun pageTitlesAndHotKeywordsReflectActiveLanguage() {
        val enRootTitle = AppLocale.withLanguageForTest(AppLanguage.English) { SettingsPage.Root.title }
        val zhRootTitle = AppLocale.withLanguageForTest(AppLanguage.Chinese) { SettingsPage.Root.title }
        assertNotEquals(enRootTitle, zhRootTitle)
        assertEquals("Settings", enRootTitle)
        assertEquals("设置", zhRootTitle)

        val enHot = AppLocale.withLanguageForTest(AppLanguage.English) { SettingsSearchIndex.hotKeywords }
        val zhHot = AppLocale.withLanguageForTest(AppLanguage.Chinese) { SettingsSearchIndex.hotKeywords }
        assertNotEquals(enHot, zhHot)
    }
}
