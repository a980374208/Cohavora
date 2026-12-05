// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import com.android.build.api.dsl.CommonExtension
import com.android.build.api.variant.AndroidComponentsExtension
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory
import org.gradle.api.DefaultTask
import org.gradle.api.GradleException
import org.gradle.api.file.ConfigurableFileCollection
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.InputFiles
import org.gradle.api.tasks.OutputDirectory
import org.gradle.api.tasks.PathSensitive
import org.gradle.api.tasks.PathSensitivity
import org.gradle.api.tasks.TaskAction
import org.gradle.api.tasks.testing.Test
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

val hostJniLibName = System.mapLibraryName("cohavora_kernel_jni")
val repoRoot = rootProject.projectDir.parentFile
val hostJniCandidates = listOf(
    File(repoRoot, "out/build/kernel-win64-relwithdebinfo/RelWithDebInfo"),
    File(repoRoot, "out/build/windows-vs2026-dev/RelWithDebInfo"),
    File(repoRoot, "out/build/windows-vs2026-dev/Debug"),
    File(repoRoot, "out/build/windows-clion-relwithdebinfo"),
    File(repoRoot, "out/build/kernel-linux-x64-relwithdebinfo"),
    File(repoRoot, "out/build/kernel-macos-arm64-relwithdebinfo")
)
val explicitHostJniDir = providers.gradleProperty("cohavoraHostJniDir")
    .orElse(providers.environmentVariable("COHAVORA_HOST_JNI_DIR"))
    .orNull
    ?.let(::File)
val resolvedHostJniDir: File = explicitHostJniDir
    ?: hostJniCandidates.firstOrNull { File(it, hostJniLibName).isFile }
    ?: hostJniCandidates.first()
val resolvedHostJniFile = File(resolvedHostJniDir, hostJniLibName)
val jniTestModules = setOf(":core-kernel", ":core-storage", ":core-network", ":core-media", ":app")
val isWindowsHost = System.getProperty("os.name").orEmpty().lowercase().contains("win")

val verifyNoKotlinKernelFallbacks by tasks.registering {
    group = "verification"
    description = "Fails if Android main Kotlin code reintroduces duplicate kernel fallback state machines."
    val androidRoot = rootProject.projectDir
    inputs.files(
        fileTree(androidRoot) {
            include("*/src/main/**/*.kt")
        }
    )
    doLast {
        val linkageAllowlist = mapOf(
            "core-kernel/src/main/java/com/cohavora/core/kernel/KernelInfoProvider.kt" to 1,
            "core-media/src/main/java/com/cohavora/core/media/OfflineMeetingSpeech.kt" to 1,
            "core-media/src/main/java/com/cohavora/core/media/MeetingRoomEngine.kt" to 2,
            "app/src/main/java/com/cohavora/android/AndroidUpdateController.kt" to 1
        )
        val linkageRegex = Regex("""\b(LinkageError|UnsatisfiedLinkError)\b""")
        val forbiddenPatterns = listOf(
            "jvm-fallback" to Regex("""jvm-fallback"""),
            "JvmFallback" to Regex("""\bJvmFallback\w*\b"""),
            "JvmSessionLifecycleDriver" to Regex("""\bJvmSessionLifecycleDriver\b"""),
            "JvmMediaIntentDriver" to Regex("""\bJvmMediaIntentDriver\b"""),
            "enableNative toggle" to Regex("""\benableNative\s*:\s*Boolean\b""")
        )
        val violations = mutableListOf<String>()
        fileTree(androidRoot) {
            include("*/src/main/**/*.kt")
        }.files.sortedBy { it.absolutePath }.forEach { ktFile ->
            val relPath = ktFile.relativeTo(androidRoot).invariantSeparatorsPath
            val text = ktFile.readText(Charsets.UTF_8)
            val linkageCount = linkageRegex.findAll(text).count()
            val maxAllowed = linkageAllowlist[relPath] ?: 0
            if (linkageCount > maxAllowed) {
                violations += "$relPath: found $linkageCount LinkageError/UnsatisfiedLinkError references (allowed <= $maxAllowed)"
            }
            for ((label, pattern) in forbiddenPatterns) {
                if (pattern.containsMatchIn(text)) {
                    violations += "$relPath: forbidden fallback pattern [$label]"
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
    description = "Validates English/Chinese strings.xml pairs, global key uniqueness, format specifiers, and XML escaping."
    val androidRoot = rootProject.projectDir
    inputs.files(
        fileTree(androidRoot) {
            include("*/src/main/res/values/strings.xml")
            include("*/src/main/res/values-zh/strings.xml")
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
            val zhEntries = parseStringsFile(zhFile)

            val missingInZh = enEntries.keys - zhEntries.keys
            val extraInZh = zhEntries.keys - enEntries.keys
            if (missingInZh.isNotEmpty() || extraInZh.isNotEmpty()) {
                throw GradleException(
                    "Key mismatch in '${modDir.name}': missingInZh=$missingInZh, extraInZh=$extraInZh"
                )
            }

            for ((key, enEntry) in enEntries) {
                val prevMod = globalKeys.putIfAbsent(key, modDir.name)
                if (prevMod != null) {
                    throw GradleException("Duplicate string key '$key' across modules '$prevMod' and '${modDir.name}'.")
                }
                if (hanRegex.containsMatchIn(enEntry.value)) {
                    throw GradleException("${modDir.name}/values/strings.xml key '$key' contains Han characters.")
                }
                val zhEntry = zhEntries.getValue(key)
                if (enEntry.hasStrayPercent) {
                    throw GradleException("${modDir.name}/values/strings.xml key '$key' has unescaped '%' (use %% or formatted=\"false\").")
                }
                if (zhEntry.hasStrayPercent) {
                    throw GradleException("${modDir.name}/values-zh/strings.xml key '$key' has unescaped '%' (use %% or formatted=\"false\").")
                }
                if (enEntry.specifiers.sorted() != zhEntry.specifiers.sorted()) {
                    throw GradleException(
                        "Format specifier mismatch in '${modDir.name}' key '$key': en=${enEntry.specifiers} vs zh=${zhEntry.specifiers}"
                    )
                }
                if (enEntry.specifiers.size >= 2) {
                    if (enEntry.hasNonPositional) {
                        throw GradleException("${modDir.name}/values/strings.xml key '$key' has >=2 placeholders without positional indices (use %1\$s, %2\$d, ...).")
                    }
                    if (zhEntry.hasNonPositional) {
                        throw GradleException("${modDir.name}/values-zh/strings.xml key '$key' has >=2 placeholders without positional indices (use %1\$s, %2\$d, ...).")
                    }
                }
            }
        }
    }
}

subprojects {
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
    tasks.withType<Test>().configureEach {
        dependsOn(verifyNoKotlinKernelFallbacks)
        dependsOn(verifyI18nResources)
        systemProperty("cohavora.i18n.androidRoot", rootProject.projectDir.absolutePath)
        providers.gradleProperty("cohavoraTestLang").orNull?.takeIf { it.isNotBlank() }?.let { lang ->
            inputs.property("cohavoraTestLang", lang)
            systemProperty("user.language", lang)
        }
        providers.gradleProperty("cohavoraTestCountry").orNull?.takeIf { it.isNotBlank() }?.let { country ->
            inputs.property("cohavoraTestCountry", country)
            systemProperty("user.country", country)
        }
        if (resolvedHostJniFile.isFile) {
            inputs.file(resolvedHostJniFile).withPropertyName("cohavoraHostJniLib")
            val currentLibPath = System.getProperty("java.library.path").orEmpty()
            val combinedLibPath = if (currentLibPath.isNotEmpty()) {
                "${resolvedHostJniDir.absolutePath}${File.pathSeparator}$currentLibPath"
            } else {
                resolvedHostJniDir.absolutePath
            }
            systemProperty("java.library.path", combinedLibPath)
            if (isWindowsHost) {
                val currentPath = System.getenv("PATH").orEmpty()
                environment(
                    "PATH",
                    if (currentPath.isNotEmpty()) {
                        "${resolvedHostJniDir.absolutePath}${File.pathSeparator}$currentPath"
                    } else {
                        resolvedHostJniDir.absolutePath
                    }
                )
            }
        }
        if (project.path in jniTestModules) {
            doFirst {
                if (!resolvedHostJniFile.isFile) {
                    throw GradleException(
                        "Missing host JNI library '$hostJniLibName' at '${resolvedHostJniFile.absolutePath}'. " +
                            "Build '--target cohavora_kernel_jni' with -DCOHAVORA_BUILD_JNI=ON " +
                            "or pass -PcohavoraHostJniDir=<dir>."
                    )
                }
            }
        }
    }
    tasks.matching { it.name == "check" }.configureEach {
        dependsOn(verifyNoKotlinKernelFallbacks)
        dependsOn(verifyI18nResources)
    }
}
