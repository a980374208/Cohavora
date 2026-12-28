# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Build the reproducible WebRTC compile-support archive."""

import argparse
import hashlib
import json
import re
import subprocess
import sys
import zipfile
from pathlib import Path


PACKAGE_ID = "webrtc-51ef663-cohavora-bssl-dual-v3-build-support"
SDK_PACKAGE_ID = "webrtc-51ef663-cohavora-bssl-dual-v3"
ARCHIVE_ROOT = "cohavora-webrtc-build-support-aaeeee8-cohavora-bssl-dual-v3"
FIXED_ZIP_TIME = (2026, 9, 26, 0, 0, 0)
UPSTREAM_PATCHES = {
    "0001-fix-audio-copy-red-iterator-underflow.patch",
}
REVISIONS = {
    "webrtc": "aaeeee8077eb0a4cad1c9494e9c6433c751ef663",
    "build": "be1a8f6dcd7df7e46320192c5e2f364e50d79bbf",
    "third_party": "a3b630c291f1cf3b711687b1c4be322d3015512e",
    "boringssl": "b94d71f87ff943a617d77f3ff029f9a01a1ec6bc",
}


def sha256(content: bytes) -> str:
    return hashlib.sha256(content).hexdigest()


def git(repository: Path, *arguments: str) -> bytes:
    return subprocess.check_output(
        ["git", "-C", str(repository), *arguments],
        # Git warnings are diagnostic text, never patch or status payload.
        stderr=subprocess.PIPE,
    )


def checked_revision(repository: Path, expected: str) -> str:
    actual = git(repository, "rev-parse", "HEAD").decode().strip()
    if actual != expected:
        raise ValueError(
            f"Unexpected revision for {repository}: expected {expected}, got {actual}")
    return actual


def zip_info(name: str) -> zipfile.ZipInfo:
    info = zipfile.ZipInfo(f"{ARCHIVE_ROOT}/{name}", FIXED_ZIP_TIME)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = 0o100644 << 16
    info.create_system = 3
    return info


def build(args):
    if args.v4:
        return build_v4(args)
    source = args.source_root.resolve()
    patches = args.patches_dir.resolve()
    upstream_patches = args.upstream_patches_dir.resolve()
    prefix_kit = args.prefix_kit.resolve()
    project = args.project_root.resolve()
    package_metadata = args.package_metadata.resolve()
    output = args.output.resolve()

    repositories = {
        "webrtc": source,
        "build": source / "build",
        "third_party": source / "third_party",
        "boringssl": source / "third_party/boringssl/src",
    }
    observed_revisions = {
        name: checked_revision(repositories[name], revision)
        for name, revision in REVISIONS.items()
    }
    package_data = json.loads(package_metadata.read_text(encoding="utf-8"))
    if package_data.get("package_id") != SDK_PACKAGE_ID:
        raise ValueError(
            f"Unexpected SDK metadata package_id: expected {SDK_PACKAGE_ID}")

    entries = {}

    def add_file(name: str, path: Path):
        if not path.is_file():
            raise ValueError(f"Missing support input: {path}")
        entries[name] = path.read_bytes()

    def add_bytes(name: str, content: bytes):
        entries[name] = content

    add_bytes("README.md", (
        "# Cohavora WebRTC compile support\n\n"
        "This archive supplements the matching WebRTC SDK package; it does "
        "not include a WebRTC source checkout. Obtain the revisions listed "
        "in metadata/package.json. The patches directory contains the SDK "
        "changes, configs contains the GN arguments, prefix-kit contains "
        "the BoringSSL symbol-prefix helpers, and packaging contains the "
        "SDK archive scripts and package metadata.\n\n"
        "Use the matching MSVC architecture and runtime ABI recorded in the "
        "manifest. Verify archive entries against metadata/checksums.sha256 "
        "before using them. Preserve the source licenses and notices.\n"
    ).encode("utf-8"))

    for patch in sorted(patches.glob("*.patch")):
        add_file(f"patches/livekit/{patch.name}", patch)
    selected_upstream_patches = [
        patch for patch in sorted(upstream_patches.glob("*.patch"))
        if patch.name in UPSTREAM_PATCHES
    ]
    if {patch.name for patch in selected_upstream_patches} != UPSTREAM_PATCHES:
        raise ValueError("The AudioEncoderCopyRed upstream backport is missing")
    for patch in selected_upstream_patches:
        add_file(f"patches/upstream/{patch.name}", patch)

    add_bytes("patches/checkout/webrtc-root.patch", git(source, "diff", "--binary"))
    add_bytes(
        "patches/checkout/chromium-build.patch",
        git(source / "build", "diff", "--binary"),
    )
    add_bytes(
        "patches/checkout/chromium-third-party-boringssl.patch",
        git(source / "third_party", "diff", "--binary", "--", "boringssl/BUILD.gn"),
    )

    for path in sorted(prefix_kit.iterdir()):
        if path.is_file():
            add_file(f"prefix-kit/{path.name}", path)

    add_file("configs/Release/args.gn", source / "out/ReleasePrefixed/args.gn")
    add_file("configs/Debug/args.gn", source / "out/DebugPrefixed/args.gn")
    add_file("packaging/package_webrtc.py", project / "build/prepare/package_webrtc.py")
    add_file("packaging/webrtc-package.json", package_metadata)
    add_file("packaging/package_webrtc_support.py", Path(__file__).resolve())

    content_hashes = {name: sha256(content) for name, content in sorted(entries.items())}
    manifest = {
        "schema_version": 1,
        "package_id": PACKAGE_ID,
        "source_checkout_included": False,
        "source_checkout_note": (
            "WebRTC checkout source is intentionally excluded; use README.md "
            "and the pinned revisions to obtain it."
        ),
        "revisions": observed_revisions,
        "boringssl_prefix": "cohavora_bssl",
        "upstream_backports": [
            "765f70d55483e2a5bafd11cbf9d8deb5f1a99b19",
        ],
        "configurations": {
            "Release": {"runtime_library": "MT", "iterator_debug_level": 0},
            "Debug": {"runtime_library": "MTd", "iterator_debug_level": 2},
        },
        "files": content_hashes,
    }
    add_bytes(
        "metadata/package.json",
        (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8"),
    )
    checksums = "".join(
        f"{sha256(content)}  {name}\n" for name, content in sorted(entries.items())
    ).encode("utf-8")
    add_bytes("metadata/checksums.sha256", checksums)

    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_name(f".{output.name}.tmp")
    temporary.unlink(missing_ok=True)
    try:
        with zipfile.ZipFile(
            temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9
        ) as archive:
            for name, content in sorted(entries.items()):
                archive.writestr(zip_info(name), content)
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)

    print(json.dumps({
        "archive": str(output),
        "file_count": len(entries),
        "sha256": sha256(output.read_bytes()),
        "size": output.stat().st_size,
    }, indent=2))


def gn_strings(path):
    values = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        match = re.fullmatch(r'\s*(\w+)\s*=\s*"([^"]*)"\s*', line)
        if match:
            values[match.group(1)] = match.group(2)
    return values


def portable_gn_args(path, configuration, has_x265=True):
    replacements = {
        "boringssl_prefix_headers": "//out/cohavora-v4-prefix/" + configuration,
        "rtc_nvenc_include_dir": "@SUPPORT_ROOT@/headers/nvenc",
        "rtc_amf_include_dir": "@SUPPORT_ROOT@/headers",
        "rtc_qsv_include_dir": "@DEPENDENCIES_ROOT@/onevpl-src/api",
        "rtc_qsv_vpl_library": "@DEPENDENCIES_ROOT@/onevpl-" + configuration + "-build/" +
            configuration + ("/vpld.lib" if configuration == "Debug" else "/vpl.lib"),
    }
    if has_x265:
        replacements.update({
            "rtc_x265_include_dir": "@DEPENDENCIES_ROOT@/x265-" + configuration + "-install/include",
            "rtc_x265_library": "@DEPENDENCIES_ROOT@/x265-" + configuration + "-install/lib/x265-static.lib",
            "rtc_x265_license_file": "@DEPENDENCIES_ROOT@/x265-src/COPYING",
        })
    omitted_keys = {"rtc_amf_test_ffmpeg_include_dir"}
    if not has_x265:
        omitted_keys.update({"rtc_x265_include_dir", "rtc_x265_library", "rtc_x265_license_file"})
    lines = ["# Portable v4 SDK configuration; build_webrtc.py expands the path tokens."]
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        match = re.match(r"\s*(\w+)\s*=", line)
        key = match.group(1) if match else None
        if key in omitted_keys:
            continue
        if key in replacements:
            lines.append(key + " = " + json.dumps(replacements[key]))
        elif key and key.endswith("_build_tests"):
            lines.append(key + " = false")
        else:
            lines.append(line)
    content = "\n".join(lines) + "\n"
    if re.search(r"[A-Za-z]:[/\\]", content):
        raise ValueError("A nonportable machine path remains in " + str(path))
    if set(replacements) - set(gn_strings(path)):
        raise ValueError("Missing codec GN configuration inputs: " + str(path))
    return content.encode("utf-8")


def build_v4(args):
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", args.archive_root):
        raise ValueError("Invalid support archive root name")
    if not re.fullmatch(r"v[0-9]+", args.release_label):
        raise ValueError("Invalid support release label")
    source = args.source_root.resolve()
    sdk = args.sdk_root.resolve()
    project = args.project_root.resolve() if args.project_root else Path(__file__).resolve().parents[2]
    output = args.output.resolve()
    prefix_kit = args.prefix_kit.resolve()
    sdk_data = json.loads(args.sdk_metadata.read_text(encoding="utf-8-sig"))
    head_revision = git(source, "rev-parse", "HEAD").decode().strip()
    if git(source, "diff", "--name-only") or git(source, "diff", "--cached", "--name-only"):
        raise ValueError("The fork checkout must have no tracked root changes")
    sdk_source = sdk_data.get("source", {})
    sdk_revision = sdk_source.get("webrtc", sdk_source.get("revision"))
    revision = sdk_revision or head_revision
    if revision != head_revision:
        git(source, "merge-base", "--is-ancestor", revision, head_revision)
        changed_since = [
            line.strip() for line in git(
                source, "diff", "--name-only", revision, head_revision
            ).decode("utf-8").splitlines() if line.strip()
        ]
        if any(not item.startswith("tools_webrtc/cohavora_sdk/") for item in changed_since):
            raise ValueError("SDK metadata does not bind the current fork revision")
    revisions = {
        "webrtc": revision,
        "build": git(source / "build", "rev-parse", "HEAD").decode().strip(),
        "third_party": git(source / "third_party", "rev-parse", "HEAD").decode().strip(),
        "boringssl": git(source / "third_party/boringssl/src", "rev-parse", "HEAD").decode().strip(),
    }
    if set(sdk_data.get("configurations", {})) != {"Debug", "Release"}:
        raise ValueError("The SDK metadata must contain both configurations")
    deps_bytes = git(source, "show", f"{revision}:DEPS")
    source_spec = {
        "repository": "https://github.com/a980374208/webrtc_hardEncoder.git",
        "branch": "m_144_hard_encoder", "revision": revision,
        "deps_sha256": sha256(deps_bytes),
    }
    branch = git(source, "branch", "--show-current").decode().strip()
    if branch != source_spec["branch"]:
        raise ValueError("Select the requested m_144_hard_encoder source branch")
    raw_config_paths = {
        name: source / "out" / ("EncoderDebug" if name == "Debug" else "ReleasePrefixed") / "args.gn"
        for name in ("Debug", "Release")
    }
    config_paths = {
        name: raw_config_paths[name] if raw_config_paths[name].is_file() else sdk / "metadata/build" / name / "args.gn"
        for name in ("Debug", "Release")
    }
    values = gn_strings(config_paths["Release"])
    has_x265 = "x265" in sdk_data["configurations"]["Release"].get("external_static_libraries", {})
    amf_include = Path(values["rtc_amf_include_dir"])
    nvenc_include = Path(values["rtc_nvenc_include_dir"])
    vpl_source = Path(values["rtc_qsv_include_dir"]).parent
    dependencies = {
        "onevpl": {"url": "https://github.com/intel/libvpl.git",
                   "revision": git(vpl_source, "rev-parse", "HEAD").decode().strip()},
        "amf_headers": {"source_url": "https://github.com/GPUOpen-LibrariesAndSDKs/AMF",
                        "version": "1.4.36", "delivery": "bundled public headers; per-file hashes below"},
        "nvenc_headers": {"source_url": "https://github.com/FFmpeg/nv-codec-headers",
                          "delivery": "bundled nvEncodeAPI.h; per-file hash below"},
    }
    x265_source = None
    if has_x265:
        x265_source = Path(values["rtc_x265_license_file"]).parent
        dependencies["x265"] = {
            "url": "https://bitbucket.org/multicoreware/x265_git.git",
            "revision": git(x265_source, "rev-parse", "HEAD").decode().strip(),
        }
    entries = {}

    def add_file(relative, path):
        if not path.is_file():
            raise ValueError("Missing public support input: " + str(path))
        entries[relative] = path.read_bytes()

    add_file("build_webrtc.py", project / "build/prepare/build_webrtc.py")
    add_file("packaging/package_webrtc.py", project / "build/prepare/package_webrtc.py")
    add_file("packaging/package_webrtc_support.py", Path(__file__).resolve())
    add_file("packaging/webrtc-package.json", args.sdk_metadata)
    # Use the SDK's reviewed ABI/profile values; no private provenance or logs.
    profile = {key: sdk_data[key] for key in
               ("schema_version", "package_id", "boringssl_prefix", "configurations")}
    profile["compile_definitions"] = sdk_data.get("compile_definitions", ["RTC_ENABLE_H265"])
    entries["packaging/webrtc-profile.json"] = (json.dumps(profile, indent=2, sort_keys=True) + "\n").encode("utf-8")
    for config in ("Debug", "Release"):
        entries["configs/" + config + "/args.gn.in"] = portable_gn_args(config_paths[config], config, has_x265)
        for name in ("boringssl_prefix_symbols.h", "boringssl_prefix_symbols_asm.h",
                     "boringssl_prefix_symbols_nasm.inc"):
            add_file("prefix-headers/" + config + "/" + name, sdk / "include/boringssl-prefix" / config / name)
    for relative, repository, tracked_path in (
            ("patches/chromium-build.patch", source / "build", "config/compiler/BUILD.gn"),
            ("patches/chromium-third-party-boringssl.patch", source / "third_party", "boringssl/BUILD.gn")):
        content = git(repository, "diff", "--binary", "--", tracked_path)
        if not content:
            raise ValueError("Missing matching nested checkout patch: " + relative)
        entries[relative] = content
    for name in ("boringssl_prefix_symbols.py", "read_symbols_pe_compat.go"):
        add_file("prefix-kit/" + name, prefix_kit / name)
    for path in sorted((amf_include / "AMF").rglob("*")):
        if path.is_file() and path.suffix.lower() in (".h", ".hpp", ".inl"):
            add_file("headers/AMF/" + path.relative_to(amf_include / "AMF").as_posix(), path)
    add_file("headers/nvenc/nvEncodeAPI.h", nvenc_include / "nvEncodeAPI.h")
    add_file("licenses/amf/LICENSE.txt", amf_include.parent / "licenses/amf/LICENSE.txt")
    add_file("licenses/nv-codec-headers/LICENSE", nvenc_include.parent.parent / "licenses/nv-codec-headers/LICENSE")
    if has_x265 and x265_source is not None:
        add_file("licenses/x265/COPYING", x265_source / "COPYING")
    add_file("licenses/onevpl/LICENSE", vpl_source / "LICENSE")
    add_file("licenses/webrtc/LICENSE", source / "LICENSE")
    add_file("licenses/webrtc/PATENTS", source / "PATENTS")
    linked_libs_note = ("webrtc.lib, x265-static.lib, and vpl[d].lib"
                        if has_x265 else "webrtc.lib and vpl[d].lib")
    deps_build_note = ("x265/oneVPL" if has_x265 else "oneVPL")
    readme = f"""# Cohavora WebRTC Windows x64 Build Support {args.release_label}

The source uses the `m_144_hard_encoder` branch of
https://github.com/a980374208/webrtc_hardEncoder directly. This package does not
contain WebRTC source code and no longer applies legacy LiveKit/root patches on
top of the old aaeeee8 checkout. See `metadata/package.json` for the exact
release commit and nested dependency revisions.

## Environment

Windows x64, Python 3.8+, Git, Chromium `depot_tools`, Visual Studio 2022 C++
toolchain with Windows SDK 10.0.26100, NASM, and CMake 3.31.x. Prebuilt
packages use MSVC 14.44; do not mix CRT, STL, or Debug/Release ABIs. Prepare the
local toolchain and `depot_tools` according to Chromium's Windows build
requirements first. All paths are passed via arguments.

## Fetching Source from Branch and Building

Run from the root of this package (replace paths with your local installation
locations; `workspace` must be a new directory, and full-core parallelism is
used by default):

```powershell
python build_webrtc.py --workspace D:/work/cohavora-webrtc --depot-tools D:/tools/depot_tools --cmake D:/tools/cmake-3.31/bin/cmake.exe --nasm D:/tools/nasm/nasm.exe --jobs $env:NUMBER_OF_PROCESSORS
python build_webrtc.py --workspace D:/work/cohavora-webrtc --depot-tools D:/tools/depot_tools --cmake D:/tools/cmake-3.31/bin/cmake.exe --nasm D:/tools/nasm/nasm.exe --jobs $env:NUMBER_OF_PROCESSORS --execute
# To reproduce this exact release commit, use another new workspace directory:
python build_webrtc.py --workspace D:/work/cohavora-webrtc-release --depot-tools D:/tools/depot_tools --cmake D:/tools/cmake-3.31/bin/cmake.exe --nasm D:/tools/nasm/nasm.exe --jobs $env:NUMBER_OF_PROCESSORS --revision release --execute
```

The first command only validates the package and prints the plan. The second
runs fork clone, `gclient sync/runhooks`, nested patches, dual-configuration
static-CRT builds of {deps_build_note}, GN/autoninja, and SDK assembly.
By default `--revision branch` fetches the latest branch revision; use
`--revision release` to reproduce this release's source, or pass a full commit
hash. If DEPS/BoringSSL is updated on the branch later, the entry point will
refuse to apply old nested patches and prefix headers, requiring an updated
support package. Existing checkouts will not be reset or overwritten.

The default output is `workspace/sdk`, containing `include`, `lib/Debug`,
`lib/Release`, `licenses`, and the ABI profile; `--sdk-output` can specify a
new directory. Debug uses `/MTd` with iterator level 2; Release uses `/MT` with
level 0. Consumers must define `RTC_ENABLE_H265` and link {linked_libs_note}
for the matching configuration, and also inherit the corresponding WebRTC
platform defines, system libraries, and `generated/prefix` include directories.
AMF/NVENC only bundle public SDK headers and license notices; OBS/FFmpeg
runtimes are not included.

## Configuration and Verification

`configs/*/args.gn.in` are templates with local paths stripped, expanded
automatically by `build_webrtc.py`. SDK builds do not enable unit test or
hardware smoke targets; run those separately per target device.
`prefix-headers` are symbol prefix headers for the pinned BoringSSL revision;
the symbol tools in `prefix-kit` are for regenerating and verifying after
BoringSSL updates, without reusing v3 verification results.
`metadata/checksums.sha256` covers the package contents (excluding itself), and
the entry point also verifies manifest hashes item by item. `packaging` contains
the SDK packaging entry point, matching download metadata, and ABI profile.

This release reuses prebuilt dual-configuration artifacts; a full rebuild from
a fresh checkout using this package is `NOT_RUN`.
Offline plan/archive verification does not equate to device, real-meeting,
long-run stability, or Production Ready status.
Please preserve all copyright and license notices in each source repository and
in this package's `licenses` directory.
"""
    mobile_platforms = {}
    mobile_readme = ""
    if args.android_sdk_root or args.ohos_arm64_sdk_root or args.ohos_x86_64_sdk_root:
        tool_dir = source / "tools_webrtc/cohavora_sdk"
        prefix_names = ("boringssl_prefix_symbols.h", "boringssl_prefix_symbols_asm.h",
                        "boringssl_prefix_symbols_nasm.inc")

        def sanitize_gn_args(path):
            lines = []
            for line in path.read_text(encoding="utf-8-sig").splitlines():
                match = re.match(r'^(\s*)(\w+)\s*=\s*"([^"\n]*)"\s*$', line)
                if match:
                    indent, key, value = match.groups()
                    if re.match(r"^[A-Za-z]:[/\\]", value) or (
                            value.startswith(("/", "\\")) and not value.startswith("//")):
                        line = f'{indent}{key} = "@{key.upper()}@"'
                lines.append(line)
            text = "\n".join(lines) + "\n"
            if re.search(r"[A-Za-z]:[/\\]", text):
                raise ValueError("Machine path remains in GN args: " + str(path))
            return text.encode("utf-8")

        def add_mobile(label, sdk_root, sdk_metadata, profile, config_dir):
            if not (sdk_root and sdk_metadata and profile):
                raise ValueError(f"{label} needs --sdk-root, --sdk-metadata and --profile")
            meta = json.loads(sdk_metadata.read_text(encoding="utf-8-sig"))
            add_file(f"packaging/webrtc-{label}-package.json", sdk_metadata)
            add_file(f"packaging/webrtc-{label}-profile.json", profile)
            for config in ("Debug", "Release"):
                entries[f"{config_dir}/configs/{config}/args.gn"] = sanitize_gn_args(
                    sdk_root / "metadata/build" / config / "args.gn")
                for name in prefix_names:
                    add_file(f"{config_dir}/prefix-headers/{config}/{name}",
                             sdk_root / "prefix" / config / name)
            mobile_platforms[label] = {
                "package_id": meta["package_id"], "platform": meta.get("platform", label),
                "libraries": {c: meta["configurations"][c]["library_sha256"]
                              for c in ("Debug", "Release")}}

        if args.android_sdk_root:
            for name in ("build_sdk.py", "android.gn.in", "source.json", "README.md"):
                add_file("android/" + name, tool_dir / name)
            add_mobile("android-arm64", args.android_sdk_root, args.android_sdk_metadata,
                       args.android_profile, "android")
            mobile_readme += (
                "\n## Android arm64-v8a\n\n"
                "`android/` 含 `build_sdk.py`、`source.json`、`android.gn.in`、去路径化 GN 参数和前缀头。"
                "在 WSL 中准备 NDK、Chromium Clang wrapper 和前缀头后执行 "
                "`python3 android/build_sdk.py --platform android-arm64 --workspace <workspace> --sdk-root <sdk> --execute`。"
                "`packaging/webrtc-android-arm64-*.json` 为下载元数据与审查 profile。\n")
        if args.ohos_arm64_sdk_root or args.ohos_x86_64_sdk_root:
            add_file("ohos/build_webrtc_ohos.py", project / "build/prepare/build_webrtc_ohos.py")
            add_file("ohos/WEBRTC-OHOS.md", project / "build/prepare/WEBRTC-OHOS.md")
            for patch in ("0002-ohos-musl-platform-thread-types.patch",
                          "0003-ohos-musl-dav1d-cpu.patch",
                          "0004-ohos-gate-libaom-av1-encoder-adapter.patch"):
                add_file("ohos/patches/" + patch, project / "build/prepare/webrtc-patches" / patch)
            add_mobile("ohos-arm64", args.ohos_arm64_sdk_root, args.ohos_arm64_sdk_metadata,
                       args.ohos_arm64_profile, "ohos/arm64")
            add_mobile("ohos-x86_64", args.ohos_x86_64_sdk_root, args.ohos_x86_64_sdk_metadata,
                       args.ohos_x86_64_profile, "ohos/x86_64")
            mobile_readme += (
                "\n## HarmonyOS NEXT (ohos-arm64 / ohos-x86_64)\n\n"
                "`ohos/` 含 `build_webrtc_ohos.py`、musl 补丁、去路径化 GN 参数和前缀头，详见 "
                "`ohos/WEBRTC-OHOS.md`。在 WSL 中准备 WebRTC 工作区后执行 "
                "`python build_webrtc_ohos.py --patches-dir ohos/patches --sdk-base <sdk> --execute`；"
                "`OHOS_SDK_NATIVE` 指向 DevEco 的 native 目录。"
                "`packaging/webrtc-ohos-*-package.json` 与 profile 供 CMake 与 prepare.py 校验。"
                "HarmonyOS 真机运行验证为 NOT_RUN。\n")
    entries["README.md"] = (readme + mobile_readme).encode("utf-8")
    hashes = {name: sha256(content) for name, content in sorted(entries.items())}
    manifest = {
        "schema_version": 1, "support_format": "fork-build-v4",
        "package_id": sdk_data["package_id"] + "-build-support",
        "sdk_package_id": sdk_data["package_id"], "source_checkout_included": False,
        "source": source_spec, "revisions": revisions, "dependencies": dependencies,
        "boringssl_prefix": "cohavora_bssl", "configurations": profile["configurations"],
        "toolchain": {"visual_studio": "2022", "msvc": "14.44", "windows_sdk": "10.0.26100.0",
                      "cmake_recommended": "3.31.x", "python_minimum": "3.8"},
        "fresh_checkout_rebuild": "NOT_RUN", "files": hashes,
    }
    if mobile_platforms:
        manifest["mobile_platforms"] = mobile_platforms
    entries["metadata/package.json"] = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8")
    entries["metadata/checksums.sha256"] = "".join(
        sha256(content) + "  " + name + "\n" for name, content in sorted(entries.items())).encode("ascii")
    archive_root = args.archive_root
    zip_time = (2026, 11, 13, 0, 0, 0) if args.release_label == "v4" else (2026, 11, 25, 0, 0, 0)
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        raise ValueError("Use a new support archive output path")
    temporary = output.with_name("." + output.name + ".tmp")
    if temporary.exists():
        raise ValueError("Temporary support archive already exists")
    try:
        with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
            for name, content in sorted(entries.items()):
                info = zipfile.ZipInfo(archive_root + "/" + name, zip_time)
                info.compress_type = zipfile.ZIP_DEFLATED
                info.external_attr = 0o100644 << 16
                info.create_system = 3
                archive.writestr(info, content)
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)
    result = {"archive": str(output), "archive_root": archive_root, "file_count": len(entries),
              "sha256": sha256(output.read_bytes()), "size": output.stat().st_size,
              "source_revision": revision, "sdk_package_id": sdk_data["package_id"]}
    print(json.dumps(result, indent=2))
    return result


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--v4", action="store_true", help="fork-backed M144 build support")
    parser.add_argument("--source-root", type=Path, required=True)
    parser.add_argument("--patches-dir", type=Path)
    parser.add_argument("--upstream-patches-dir", type=Path)
    parser.add_argument("--prefix-kit", type=Path, required=True)
    parser.add_argument("--project-root", type=Path)
    parser.add_argument("--package-metadata", type=Path)
    parser.add_argument("--sdk-root", type=Path)
    parser.add_argument("--sdk-metadata", type=Path)
    parser.add_argument("--archive-root",
                        default="cohavora-webrtc-build-support-m144-cohavora-bssl-dual-v4")
    parser.add_argument("--release-label", default="v4")
    for prefix in ("android", "ohos-arm64", "ohos-x86_64"):
        for suffix in ("sdk-root", "sdk-metadata", "profile"):
            parser.add_argument(f"--{prefix}-{suffix}", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    required = ("sdk_root", "sdk_metadata") if args.v4 else (
        "patches_dir", "upstream_patches_dir", "project_root", "package_metadata")
    for name in required:
        if getattr(args, name) is None:
            parser.error("missing --" + name.replace("_", "-"))
    return args


if __name__ == "__main__":
    try:
        build(parse_args())
    except (OSError, ValueError, subprocess.CalledProcessError) as exception:
        print(f"[ERROR] {exception}", file=sys.stderr)
        sys.exit(1)
