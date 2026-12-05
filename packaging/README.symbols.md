# 发布符号归档

使用 Python 3.11 及以上版本。构建完成后，从同一个构建目录取得二进制和符号，在清理构建目录之前执行归档。归档根建议使用 `out/release-symbols` 或发布系统的内部产物目录。

## Android ARM64

用 NDK 的 LLVM 工具校验 APK 原生库的 GNU Build ID。Kernel 输入是 Gradle 打包时选用的原始 JNI 库。Renderer 输入使用 `core-media` 的 Release `copyReleaseJniLibsProjectOnly` 输出。两份输入均须包含 DWARF。R8 mapping 同时检查 DEX 中的 `pg-map-id` 和 mapping 正文的哈希。

```powershell
python packaging/archive_symbols.py android --apk <release-apk> --mapping <release-mapping.txt> --kernel <unstripped-kernel.so> --renderer <unstripped-renderer.so> --llvm-bin <ndk-llvm-bin> --output-dir out/release-symbols
```

先按 `manifest.json` 核对 APK 哈希及崩溃记录里的模块 Build ID，再用相应的归档 `.so` 执行 `llvm-addr2line -f -C -e <archived-so> <module-relative-pc>`。托管栈使用同版 R8 的 Retrace 和归档中的 `mapping.txt`。

## Windows

用 LLVM 的 `llvm-readobj` 和 `llvm-pdbutil` 核对实际发布的 PE 与 PDB 的 CodeView GUID、age。应用、DX11 和 OpenGL 模块各传一组 `--module`。

```powershell
python packaging/archive_symbols.py windows --module <Cohavora.exe> <Cohavora.pdb> --module <dx11-dll> <dx11-pdb> --module <opengl-dll> <opengl-pdb> --llvm-bin <llvm-bin> --output-dir out/release-symbols
```

归档内的 PE 与 PDB 同目录摆放。用 `llvm-symbolizer --relative-address --obj=<archived-pe> <module-relative-pc>` 可离线解析函数和源码行。

省略 `--output-dir` 可核验一组现有文件，并打印身份与哈希。本工具在所有校验通过后才落地归档，不覆盖已有归档。PDB、DWARF 和 mapping 仅随内部符号产物保存。
