# Cohavora Windows x64 Qt 6.11.0 / Libraries 源码获取与重编

本文与以下正式依赖归档配套，Release 发布时应作为同级资产上传至 Tag `dependencies-qt-6.11.0-20261220`（旧 Tag `dependencies-qt-5.15.18-20260925` 需继续保留，供 Ubuntu Linux Qt 5.15.18 与历史提交构建使用）：

- 归档：`cohavora-libraries-win64-qt-6.11.0-20261220.zip`
- 大小：`172,610,042` 字节
- SHA-256：`6e8ecd24858f1b6bcabff8775cc931405b4a1d0a152b8454124fb4642fa0f480`
- 归档根目录：`Libraries/win64`

本文用于定位上游源码、重建归档中的库，以及在修改源码后生成新的正式归档。归档是可直接使用的构建输入，不是所有上游仓库的完整历史副本。

## 1. 归档内容和源码边界

`Libraries/win64` 正式归档仅打包以下三个顶层目录（`package_libraries.py` 通过 `INCLUDED_TOP_DIRS` 白名单过滤，避免将已退役的 `Qt-5.15.18`、`tg_angle` 或外部编译树打入包内）：

| 目录 | 版本或提交 | 归档内容 | 上游源码 |
|---|---|---|---|
| `Qt-6.11.0` | Qt 6.11.0 | 静态 Qt 安装树（`qtbase`、`qtsvg`、`qtimageformats`、`qtshadertools`）、插件、`qsb.exe`、CMake 元数据、Linguist 工具与中文 catalog | `https://code.qt.io/cgit/qt/qt5.git`（Tag `v6.11.0`） |
| `zlib` | 1.3.1 / `51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf` | 源码及 Debug/Release 静态库产物 | `https://github.com/madler/zlib.git` |
| `mozjpeg` | 4.1.5 / `6c9f0897afa1c2738d7222a0a9ab49e8b536a267` | 源码及 Debug/Release 静态库产物 | `https://github.com/mozilla/mozjpeg.git` |

说明：
- `tg_angle` 已随 Windows 桌面迁移至 Qt 6.11.0 原生 D3D11 / OpenGL RHI 退役，不再需要构建或打入本归档。
- `libwebp` 与 `OpenSSL` 由项目 vcpkg manifest（`build/vcpkg/vcpkg.json`）统一提供；构建 Qt `qtimageformats` 时通过 `-DCMAKE_PREFIX_PATH` 指向 `vcpkg_installed/x64-windows-static` 启用 `-DFEATURE_system_webp=ON`，网络层 TLS 启用 `-schannel`。

## 2. 工具链

在 **x64 Native Tools Command Prompt for Visual Studio** 中执行后续命令。当前正式归档使用的工具链指纹（与 `Qt-6.11.0/sbom/qtbase-6.11.0.spdx` 一致）为：

- Windows x64
- Visual Studio 2026（MSVC `19.51.36260.0`）
- Windows SDK `10.0.26100.0`
- CMake `4.3.0`
- `Ninja` / `Ninja Multi-Config`
- NASM（用于构建 mozjpeg SIMD 代码）
- Git 和 Python 3

修改源码后可使用兼容的更新版工具链，但必须保持 x64、静态运行库 `/MT`、Qt `-static -static-runtime` 与当前依赖版本一致。

本文命令使用以下目录布局：

```text
C:\work\cohavora-deps\
  Libraries\win64\
    qt_6.11.0\        # Qt 6.11.0 源码（不进入正式归档）
    Qt-6.11.0\        # Qt 6.11.0 安装前缀（进入正式归档）
    zlib\             # 进入正式归档
    mozjpeg\          # 进入正式归档
```

在命令提示符中初始化路径：

```bat
set "ROOT=C:\work\cohavora-deps"
set "LIBS_DIR=%ROOT%\Libraries\win64"
set "QT_SRC=%LIBS_DIR%\qt_6.11.0"
set "QT_BUILD=%ROOT%\build\qt-6.11.0"
set "QT_PREFIX=%LIBS_DIR%\Qt-6.11.0"
set "VCPKG_INSTALLED=C:\path\to\Cohavora\deps\vcpkg_installed\x64-windows-static"
mkdir "%LIBS_DIR%"
cd /d "%LIBS_DIR%"
```

## 3. 获取固定源码

```bat
git clone https://github.com/madler/zlib.git zlib
git -C zlib checkout 51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf

git clone https://github.com/mozilla/mozjpeg.git mozjpeg
git -C mozjpeg checkout 6c9f0897afa1c2738d7222a0a9ab49e8b536a267

git clone --branch v6.11.0 --depth 1 https://code.qt.io/qt/qt5.git qt_6.11.0
cd /d "%QT_SRC%"
perl init-repository --module-subset=qtbase,qtsvg,qtimageformats,qtshadertools,qttools,qttranslations
```

## 4. 构建 zlib 与 mozjpeg

### zlib 1.3.1

```bat
cmake -S "%LIBS_DIR%\zlib" -B "%LIBS_DIR%\zlib" -G "Ninja Multi-Config" ^
  -DCMAKE_MSVC_RUNTIME_LIBRARY="MultiThreaded$<$<CONFIG:Debug>:Debug>" ^
  -DCMAKE_POLICY_DEFAULT_CMP0091=NEW ^
  -DCMAKE_C_FLAGS="/DZLIB_WINAPI" ^
  -DZLIB_BUILD_EXAMPLES=OFF
cmake --build "%LIBS_DIR%\zlib" --config Debug --parallel %NUMBER_OF_PROCESSORS%
cmake --build "%LIBS_DIR%\zlib" --config Release --parallel %NUMBER_OF_PROCESSORS%
```

关键产物：

```text
zlib\Debug\zlibstaticd.lib
zlib\Release\zlibstatic.lib
```

### mozjpeg 4.1.5

```bat
cmake -S "%LIBS_DIR%\mozjpeg" -B "%LIBS_DIR%\mozjpeg" -G "Ninja Multi-Config" ^
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 ^
  -DWITH_JPEG8=ON ^
  -DPNG_SUPPORTED=OFF
cmake --build "%LIBS_DIR%\mozjpeg" --config Debug --parallel %NUMBER_OF_PROCESSORS%
cmake --build "%LIBS_DIR%\mozjpeg" --config Release --parallel %NUMBER_OF_PROCESSORS%
```

关键产物：

```text
mozjpeg\Debug\jpeg-static.lib
mozjpeg\Release\jpeg-static.lib
```

## 5. 配置与构建静态 Qt 6.11.0

在独立的构建目录中配置并构建 `qtbase`、`qtsvg`、`qtimageformats` 与 `qtshadertools`（含 `qsb.exe`）：

```bat
mkdir "%QT_BUILD%"
cd /d "%QT_BUILD%"
call "%QT_SRC%\configure.bat" ^
  -prefix "%QT_PREFIX%" ^
  -release ^
  -opensource ^
  -confirm-license ^
  -static ^
  -static-runtime ^
  -nomake examples ^
  -nomake tests ^
  -opengl desktop ^
  -schannel ^
  -no-dbus ^
  -no-icu ^
  -no-sql-sqlite ^
  -no-sql-odbc ^
  -qt-pcre ^
  -qt-harfbuzz ^
  -qt-freetype ^
  -qt-libpng ^
  -system-zlib ^
  -system-libjpeg ^
  -submodules qtbase,qtsvg,qtimageformats,qtshadertools ^
  -- ^
  -DBUILD_qtbase=ON ^
  -DBUILD_qtsvg=ON ^
  -DBUILD_qtimageformats=ON ^
  -DBUILD_qtshadertools=ON ^
  -GNinja ^
  -DCMAKE_PREFIX_PATH="%VCPKG_INSTALLED%" ^
  -DZLIB_INCLUDE_DIR="%VCPKG_INSTALLED%\include" ^
  -DZLIB_LIBRARY="%VCPKG_INSTALLED%\lib\zs.lib" ^
  -DJPEG_INCLUDE_DIR="%LIBS_DIR%\mozjpeg" ^
  -DJPEG_LIBRARY="%LIBS_DIR%\mozjpeg\release\jpeg-static.lib" ^
  -DFEATURE_system_webp=ON

cmake --build "%QT_BUILD%" --parallel %NUMBER_OF_PROCESSORS%
cmake --install "%QT_BUILD%"
```

## 6. 构建 Linguist 工具与简体中文 catalog

正式归档还要求与 Qt 6.11.0 版本一致的 `lupdate.exe`、`lrelease.exe` 与 `qtbase_zh_CN.qm`：

```bat
set "QTTOOLS_BUILD=%ROOT%\build\qttools-6.11.0"
cmake -S "%QT_SRC%\qttools" -B "%QTTOOLS_BUILD%" -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_PREFIX_PATH="%QT_PREFIX%" ^
  -DCMAKE_INSTALL_PREFIX="%QT_PREFIX%" ^
  -DQT_BUILD_EXAMPLES=OFF ^
  -DQT_BUILD_TESTS=OFF ^
  -DFEATURE_assistant=OFF ^
  -DFEATURE_designer=OFF ^
  -DFEATURE_kmap2qmap=OFF ^
  -DFEATURE_pixeltool=OFF ^
  -DFEATURE_qdbus=OFF ^
  -DFEATURE_qdoc=OFF ^
  -DFEATURE_qtattributionsscanner=OFF ^
  -DFEATURE_qtdiag=OFF ^
  -DFEATURE_qtplugininfo=OFF ^
  -DFEATURE_linguist=ON
cmake --build "%QTTOOLS_BUILD%" --target lupdate lrelease --parallel %NUMBER_OF_PROCESSORS%
copy /y "%QTTOOLS_BUILD%\bin\lupdate.exe" "%QT_PREFIX%\bin\lupdate.exe"
copy /y "%QTTOOLS_BUILD%\bin\lrelease.exe" "%QT_PREFIX%\bin\lrelease.exe"

mkdir "%QT_PREFIX%\translations"
"%QT_PREFIX%\bin\lrelease.exe" ^
  "%QT_SRC%\qttranslations\translations\qtbase_zh_CN.ts" ^
  -qm "%QT_PREFIX%\translations\qtbase_zh_CN.qm"
```

## 7. 修改、验证和重新归档

1. 在固定源码提交上完成修改，记录补丁或新提交；不要只手工替换 `.lib`、`.exe` 或头文件。
2. 将最终产物目录 `Qt-6.11.0`、`zlib`、`mozjpeg` 放到 Cohavora 的 `deps/Libraries/win64`。
3. 生成确定性归档并刷新校验元数据：

```bat
cd /d C:\path\to\Cohavora
python -B build\prepare\package_libraries.py
```

4. 如更新了本文中的归档大小或 SHA-256 核验记录，可不重压 ZIP 直接刷新元数据：

```bat
python -B build\prepare\package_libraries.py --metadata-only
```

5. 使用新 Tag `dependencies-qt-6.11.0-20261220` 发布归档与同级重编指南，不要覆盖或删除旧 Tag `dependencies-qt-5.15.18-20260925`。
6. 在干净环境验证依赖准备与满核 Release 构建：

```bat
python -B build\prepare\prepare.py
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release --parallel %NUMBER_OF_PROCESSORS%
```

## 8. 快速核验正式资产

PowerShell：

```powershell
$archive = 'cohavora-libraries-win64-qt-6.11.0-20261220.zip'
(Get-Item -LiteralPath $archive).Length
(Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
```

预期输出：

```text
172610042
6e8ecd24858f1b6bcabff8775cc931405b4a1d0a152b8454124fb4642fa0f480
```

如版本、编译参数、编译器或任一文件发生变化，应生成新的归档和校验元数据，而不是继续沿用旧哈希。
