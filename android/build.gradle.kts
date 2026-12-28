// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import com.android.build.api.dsl.CommonExtension
import com.android.build.api.variant.AndroidComponentsExtension
import groovy.json.JsonSlurper
import java.io.File
import java.io.IOException
import java.security.GeneralSecurityException
import java.security.KeyStore
import java.security.MessageDigest
import java.security.PrivateKey
import java.security.cert.X509Certificate
import java.util.HexFormat
import javax.naming.ldap.LdapName
import javax.xml.parsers.DocumentBuilderFactory
import org.gradle.api.DefaultTask
import org.gradle.api.GradleException
import org.gradle.api.Project
import org.gradle.api.file.ConfigurableFileCollection
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.InputFiles
import org.gradle.api.tasks.OutputDirectory
import org.gradle.api.tasks.PathSensitive
import org.gradle.api.tasks.PathSensitivity
import org.gradle.api.tasks.TaskAction
import org.w3c.dom.Element

plugins {
    alias(libs.plugins.android.application) apply false
    alias(libs.plugins.android.library) apply false
    alias(libs.plugins.kotlin.android) apply false
}

abstract class GenerateCohavoraStringsTask : DefaultTask() {
    @get:InputFiles
    @get:PathSensitive(PathSensitivity.RELATIVE)
    abstract val stringsXmlFiles: ConfigurableFileCollection

    @get:Input
    abstract val packageName: Property<String>

    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @TaskAction
    fun generate() {
        val outRoot = outputDir.get().asFile
        outRoot.deleteRecursively()
        val pkg = packageName.get().trim()
        require(pkg.isNotEmpty()) { "Namespace/packageName must not be empty for S.kt generation." }
        val pkgDir = File(outRoot, pkg.replace('.', '/'))
        pkgDir.mkdirs()

        val keys = mutableListOf<String>()
        val xmlFile = stringsXmlFiles.files.firstOrNull { it.isFile }
        if (xmlFile != null) {
            val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(xmlFile)
            val nodes = doc.documentElement.getElementsByTagName("string")
            for (i in 0 until nodes.length) {
                val el = nodes.item(i) as? Element ?: continue
                val name = el.getAttribute("name").trim()
                if (name.isNotEmpty()) {
                    keys += name
                }
            }
        }

        val sb = StringBuilder()
        sb.append("package ").append(pkg).append("\n\n")
        if (keys.isNotEmpty() && pkg != "com.cohavora.core.model") {
            sb.append("import com.cohavora.core.model.AppStringRef\n\n")
        } else if (keys.isNotEmpty()) {
            sb.append("\n")
        }
        sb.append("object S {\n")
        for (key in keys) {
            sb.append("    val ").append(key).append(" = AppStringRef(R.string.").append(key)
                .append(", \"").append(key).append("\")\n")
        }
        sb.append("}\n")
        File(pkgDir, "S.kt").writeText(sb.toString(), Charsets.UTF_8)
    }
}

val verifyNoKotlinKernelFallbacks by tasks.registering {
    group = "verification"
    description = "Fails if Android main Kotlin code reintroduces duplicate kernel fallback state machines."
    val androidRoot = rootProject.projectDir
    val rulesFile = File(androidRoot.parentFile, "build/checks/android_contract_rules.json")
    inputs.file(rulesFile)
    inputs.files(
        fileTree(androidRoot) {
            include("*/src/main/**/*.kt", "*/src/main/**/*.java")
        }
    )
    doLast {
        @Suppress("UNCHECKED_CAST")
        val rules = JsonSlurper().parse(rulesFile) as Map<String, Any>
        @Suppress("UNCHECKED_CAST")
        val linkageAllowlist = (rules["linkage_allowlist"] as Map<String, Number>).mapValues { it.value.toInt() }
        val linkageRegex = Regex("""\b(LinkageError|UnsatisfiedLinkError)\b""")
        @Suppress("UNCHECKED_CAST")
        val forbiddenPatterns = (rules["forbidden_fallback_patterns"] as List<Map<String, String>>).map {
            it.getValue("label") to Regex(it.getValue("pattern"))
        }
        val nativeRunCatchingRegex = Regex(
            rules["native_run_catching_regex"] as String,
            setOf(RegexOption.DOT_MATCHES_ALL)
        )
        val errorRethrowSuffixRegex = Regex(rules["error_rethrow_suffix_regex"] as String)
        val violations = mutableListOf<String>()
        fileTree(androidRoot) {
            include("*/src/main/**/*.kt", "*/src/main/**/*.java")
        }.files.sortedBy { it.absolutePath }.forEach { ktFile ->
            val relPath = ktFile.relativeTo(androidRoot).invariantSeparatorsPath
            val text = ktFile.readText(Charsets.UTF_8)
            // A Java ABI check that throws immediately is not a fallback.
            val linkageText = if (ktFile.extension == "java") {
                text.replace(Regex("""\bthrow\s+new\s+UnsatisfiedLinkError\s*\("""), "")
            } else text
            val linkageCount = linkageRegex.findAll(linkageText).count()
            val maxAllowed = linkageAllowlist[relPath] ?: 0
            if (linkageCount > maxAllowed) {
                violations += "$relPath: found $linkageCount LinkageError/UnsatisfiedLinkError references (allowed <= $maxAllowed)"
            }
            for ((label, pattern) in forbiddenPatterns) {
                if (pattern.containsMatchIn(text)) {
                    violations += "$relPath: forbidden fallback pattern [$label]"
                }
            }
            if (ktFile.extension == "kt") {
                for (match in nativeRunCatchingRegex.findAll(text)) {
                    val tail = text.substring(match.range.last + 1)
                    if (!errorRethrowSuffixRegex.containsMatchIn(tail)) {
                        val lineNum = text.substring(0, match.range.first).count { it == '\n' } + 1
                        violations += "$relPath:$lineNum: bare runCatching wrapping native/JNI call without .onFailure { if (it is Error) throw it }"
                    }
                }
            }
        }
        if (violations.isNotEmpty()) {
            throw GradleException(
                "Detected forbidden Kotlin kernel fallback / LinkageError downgrade paths in Android src/main:\n" +
                    violations.joinToString("\n") { " - $it" }
            )
        }
    }
}

val verifyI18nResources by tasks.registering {
    group = "verification"
    description = "Validates multi-locale strings.xml sets, global key uniqueness, format specifiers, and XML escaping."
    val androidRoot = rootProject.projectDir
    val rulesFile = File(androidRoot.parentFile, "build/checks/android_contract_rules.json")
    val localesFile = File(androidRoot.parentFile, "build/i18n/locales.json")
    inputs.file(rulesFile)
    if (localesFile.isFile) inputs.file(localesFile)
    inputs.files(
        fileTree(androidRoot) {
            include("*/src/main/res/values/strings.xml")
            include("*/src/main/res/values-*/strings.xml")
        }
    )
    doLast {
        data class ParsedEntry(
            val value: String,
            val formatted: Boolean,
            val specifiers: List<String>,
            val hasPositional: Boolean,
            val hasNonPositional: Boolean,
            val hasStrayPercent: Boolean
        )

        val hanRegex = Regex("""[\u4e00-\u9fff]""")
        @Suppress("UNCHECKED_CAST")
        val rules = JsonSlurper().parse(rulesFile) as Map<String, Any>
        @Suppress("UNCHECKED_CAST")
        val nativeLanguageEndonymTokens = (rules["native_language_endonym_tokens"] as Map<String, List<String>>)
        val specRegex = Regex("""%(?:(\d+)\$)?[-#+ 0,(]*(?:\d+)?(?:\.\d+)?[a-zA-Z]""")

        fun parseStringsFile(file: File): Map<String, ParsedEntry> {
            val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(file)
            val result = linkedMapOf<String, ParsedEntry>()
            val nodes = doc.documentElement.getElementsByTagName("string")
            for (i in 0 until nodes.length) {
                val el = nodes.item(i) as? Element ?: continue
                val key = el.getAttribute("name").trim()
                if (key.isEmpty()) {
                    throw GradleException("${file.relativeTo(androidRoot)}: <string> element missing 'name' attribute.")
                }
                if (!key.matches(Regex("""[a-z][a-z0-9_]*"""))) {
                    throw GradleException("${file.relativeTo(androidRoot)}: invalid string key '$key' (must match [a-z][a-z0-9_]*).")
                }
                if (result.containsKey(key)) {
                    throw GradleException("${file.relativeTo(androidRoot)}: duplicate string key '$key'.")
                }
                val raw = el.textContent ?: ""
                val trimmed = raw.trim()
                val isQuoted = trimmed.length >= 2 && trimmed.startsWith("\"") && trimmed.endsWith("\"")
                if (!isQuoted) {
                    var idx = 0
                    while (idx < raw.length) {
                        val ch = raw[idx]
                        if (ch == '\\') {
                            idx += 2
                            continue
                        }
                        if (ch == '\'') {
                            throw GradleException("${file.relativeTo(androidRoot)}: unescaped apostrophe in '$key'. Use \\' or wrap in double quotes.")
                        }
                        idx++
                    }
                }
                val formatted = el.getAttribute("formatted") != "false"
                val specs = mutableListOf<String>()
                var hasPos = false
                var hasNonPos = false
                var strayPercent = false
                if (formatted) {
                    val noEscapedPct = raw.replace("%%", "")
                    val matchedRanges = mutableListOf<IntRange>()
                    for (m in specRegex.findAll(noEscapedPct)) {
                        matchedRanges += m.range
                        val posGroup = m.groups[1]?.value
                        if (posGroup != null) hasPos = true else hasNonPos = true
                        val conv = m.value.last()
                        val argIndex = posGroup ?: (specs.size + 1).toString()
                        specs += "$argIndex:$conv"
                    }
                    for (idx in noEscapedPct.indices) {
                        if (noEscapedPct[idx] == '%' && matchedRanges.none { idx in it }) {
                            strayPercent = true
                            break
                        }
                    }
                }
                result[key] = ParsedEntry(raw, formatted, specs, hasPos, hasNonPos, strayPercent)
            }
            return result
        }

        val extraDirs: List<String> = if (localesFile.isFile) {
            @Suppress("UNCHECKED_CAST")
            val parsedLocales = JsonSlurper().parse(localesFile) as? Map<String, Any>
                ?: throw GradleException("Invalid i18n locale manifest: ${localesFile.path} must be a JSON object.")
            @Suppress("UNCHECKED_CAST")
            val list = parsedLocales["locales"] as? List<Map<String, Any>>
                ?: throw GradleException("Invalid i18n locale manifest: ${localesFile.path} must contain a 'locales' array.")
            val dirs = list.mapNotNull { it["android_values_dir"]?.toString() }.filter { it.isNotBlank() && it != "values" }
            if (dirs.isEmpty()) {
                throw GradleException("Invalid i18n locale manifest: ${localesFile.path} produced no non-default android_values_dir entries.")
            }
            dirs
        } else {
            throw GradleException(
                "Missing required i18n locale manifest: ${localesFile.path}. Ensure build/i18n/locales.json is present and tracked."
            )
        }
        val moduleDirs = androidRoot.listFiles()?.filter { it.isDirectory }?.sortedBy { it.name }.orEmpty()
        val globalKeys = mutableMapOf<String, String>()
        for (modDir in moduleDirs) {
            val enFile = File(modDir, "src/main/res/values/strings.xml")
            val zhFile = File(modDir, "src/main/res/values-zh/strings.xml")
            if (!enFile.exists() && !zhFile.exists()) continue
            if (enFile.exists() != zhFile.exists()) {
                throw GradleException("Module '${modDir.name}' must define both values/strings.xml and values-zh/strings.xml.")
            }
            val enEntries = parseStringsFile(enFile)
            for ((key, enEntry) in enEntries) {
                val prevMod = globalKeys.putIfAbsent(key, modDir.name)
                if (prevMod != null) {
                    throw GradleException("Duplicate string key '$key' across modules '$prevMod' and '${modDir.name}'.")
                }
                val strippedEndonyms = (nativeLanguageEndonymTokens[key] ?: emptyList())
                    .fold(enEntry.value) { acc, tok -> acc.replace(tok, "") }
                if (hanRegex.containsMatchIn(strippedEndonyms)) {
                    throw GradleException("${modDir.name}/values/strings.xml key '$key' contains Han characters.")
                }
                if (enEntry.hasStrayPercent) {
                    throw GradleException("${modDir.name}/values/strings.xml key '$key' has unescaped '%' (use %% or formatted=\"false\").")
                }
                if (enEntry.specifiers.size >= 2 && enEntry.hasNonPositional) {
                    throw GradleException("${modDir.name}/values/strings.xml key '$key' has >=2 placeholders without positional indices (use %1\$s, %2\$d, ...).")
                }
            }
            for (vdir in extraDirs) {
                val locFile = File(modDir, "src/main/res/$vdir/strings.xml")
                if (!locFile.isFile) {
                    throw GradleException("Module '${modDir.name}' missing $vdir/strings.xml.")
                }
                val locEntries = parseStringsFile(locFile)
                val missingInLoc = enEntries.keys - locEntries.keys
                val extraInLoc = locEntries.keys - enEntries.keys
                if (missingInLoc.isNotEmpty() || extraInLoc.isNotEmpty()) {
                    throw GradleException(
                        "Key mismatch in '${modDir.name}/$vdir': missing=$missingInLoc, extra=$extraInLoc"
                    )
                }
                for ((key, enEntry) in enEntries) {
                    val locEntry = locEntries.getValue(key)
                    if (locEntry.hasStrayPercent) {
                        throw GradleException("${modDir.name}/$vdir/strings.xml key '$key' has unescaped '%' (use %% or formatted=\"false\").")
                    }
                    if (enEntry.specifiers.sorted() != locEntry.specifiers.sorted()) {
                        throw GradleException(
                            "Format specifier mismatch in '${modDir.name}/$vdir' key '$key': en=${enEntry.specifiers} vs $vdir=${locEntry.specifiers}"
                        )
                    }
                    if (enEntry.specifiers.size >= 2 && locEntry.hasNonPositional) {
                        throw GradleException("${modDir.name}/$vdir/strings.xml key '$key' has >=2 placeholders without positional indices (use %1\$s, %2\$d, ...).")
                    }
                }
            }
        }
    }
}

fun releaseSettingFor(project: Project, variable: String, property: String): String? =
    project.providers.environmentVariable(variable)
        .orElse(project.providers.gradleProperty(property))
        .orNull

fun verifyProductionReleaseSigning(project: Project) {
    val releaseStorePath = releaseSettingFor(project, "COHAVORA_KEYSTORE_PATH", "cohavoraKeystorePath")
    val releaseStorePassword = releaseSettingFor(project, "COHAVORA_KEYSTORE_PASSWORD", "cohavoraKeystorePassword")
    val releaseKeyAlias = releaseSettingFor(project, "COHAVORA_KEY_ALIAS", "cohavoraKeyAlias")
    val releaseKeyPassword = releaseSettingFor(project, "COHAVORA_KEY_PASSWORD", "cohavoraKeyPassword")
    val releaseSigner = releaseSettingFor(project, "COHAVORA_SIGNER_SHA256", "cohavoraSignerSha256")

    val storePath = releaseStorePath?.takeIf(String::isNotBlank)
    val alias = releaseKeyAlias?.takeIf(String::isNotBlank)
    val expected = releaseSigner?.replace(":", "")?.lowercase()
    if (storePath == null || releaseStorePassword.isNullOrEmpty() || alias == null ||
        releaseKeyPassword.isNullOrEmpty() || expected == null || !expected.matches(Regex("[0-9a-f]{64}"))
    ) {
        throw GradleException(
            "Release signing for ${project.path} requires a keystore, passwords, key alias, and the channel certificate SHA-256. Use assembleLocalRelease for local testing."
        )
    }
    val storeFile = project.file(storePath).takeIf { it.isFile } ?: project.rootProject.file(storePath)
    val password = releaseStorePassword.toCharArray()
    val keyPassword = releaseKeyPassword.toCharArray()
    val certificate = try {
        val store = KeyStore.getInstance(storeFile, password)
        val cert = store.getCertificate(alias) as? X509Certificate
        if (cert == null || store.getKey(alias, keyPassword) !is PrivateKey) {
            throw GradleException("The release signing alias must have an X.509 certificate and private key.")
        }
        cert.checkValidity()
        cert
    } catch (_: GeneralSecurityException) {
        throw GradleException("Unable to validate the release signing key or certificate.")
    } catch (_: IOException) {
        throw GradleException("Unable to open the release keystore.")
    } finally {
        password.fill('\u0000')
        keyPassword.fill('\u0000')
    }
    val debugSubject = LdapName(certificate.subjectX500Principal.name).rdns.any {
        it.type.equals("CN", ignoreCase = true) &&
            it.value.toString().equals("Android Debug", ignoreCase = true)
    }
    if (alias.equals("androiddebugkey", ignoreCase = true) || debugSubject) {
        throw GradleException("The Android debug key is reserved for local builds.")
    }
    val actual = HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(certificate.encoded))
    if (actual != expected) {
        throw GradleException("Release signing certificate SHA-256 does not match the configured channel.")
    }
}

subprojects {
    pluginManager.withPlugin("com.android.application") {
        val verifySigningTask = tasks.register("verifyReleaseSigning") {
            group = "verification"
            description = "Verify the configured production keystore and distribution certificate."
            doLast {
                verifyProductionReleaseSigning(project)
            }
        }
        val appComponents = extensions.getByType(AndroidComponentsExtension::class.java)
        appComponents.onVariants { variant ->
            if (variant.buildType == "release" || variant.buildType == "directRelease") {
                val capName = variant.name.replaceFirstChar { it.uppercaseChar() }
                val releaseGateTasks = setOf(
                    "pre${capName}Build",
                    "validateSigning${capName}",
                    "package${capName}",
                    "sign${capName}Bundle"
                )
                tasks.matching { it.name in releaseGateTasks }.configureEach {
                    dependsOn(verifySigningTask)
                }
            }
        }
    }
    if (project.path != ":core-kernel") {
        pluginManager.withPlugin("com.android.base") {
            val androidComponents = extensions.getByType(AndroidComponentsExtension::class.java)
            val commonExt = extensions.getByType(CommonExtension::class.java)
            androidComponents.onVariants { variant ->
                val capName = variant.name.replaceFirstChar { it.uppercaseChar() }
                val genTask = tasks.register("generate${capName}CohavoraStrings", GenerateCohavoraStringsTask::class.java) {
                    stringsXmlFiles.from(project.layout.projectDirectory.file("src/main/res/values/strings.xml"))
                    packageName.set(provider { commonExt.namespace ?: "" })
                    outputDir.set(project.layout.buildDirectory.dir("generated/source/cohavoraStrings/${variant.name}"))
                }
                variant.sources.java?.addGeneratedSourceDirectory(genTask, GenerateCohavoraStringsTask::outputDir)
            }
        }
    }
    tasks.matching { it.name == "check" }.configureEach {
        dependsOn(verifyNoKotlinKernelFallbacks)
        dependsOn(verifyI18nResources)
    }
}
