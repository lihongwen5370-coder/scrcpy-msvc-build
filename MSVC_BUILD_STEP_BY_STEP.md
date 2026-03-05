# Visual Studio 2022 编译 scrcpy 完整指南

## 📋 前置要求

- Windows 10/11 64位
- 至少 20GB 可用磁盘空间（VS + vcpkg + 源码）
- 稳定的网络连接（下载约 5GB 依赖）

---

## 步骤 1：安装 Visual Studio 2022（约 30 分钟）

### 1.1 下载安装程序
访问：https://visualstudio.microsoft.com/zh-hans/downloads/

下载 **Visual Studio Community 2022**（免费版）

### 1.2 安装工作负载
运行安装程序，选择以下工作负载：

```
☑ 使用 C++ 的桌面开发
   ├── Windows 11 SDK (10.0.22621.0)
   ├── MSVC v143 - VS 2022 C++ x64/x86 生成工具（最新）
   ├── C++ CMake 工具 for Windows
   └── 适用于 Windows 的 C++ Clang 编译器（可选）
```

**注意**：勾选 "使用 C++ 的桌面开发" 会自动选择必需的组件。

### 1.3 验证安装
安装完成后，打开 **Developer Command Prompt for VS 2022**：

```cmd
# 在开始菜单搜索 "Developer Command Prompt for VS 2022"
# 运行：
cl
```

如果显示版本信息（如 "Microsoft (R) C/C++ Optimizing Compiler Version 19.x"），说明安装成功。

---

## 步骤 2：安装 vcpkg（约 10 分钟）

### 2.1 克隆 vcpkg
```powershell
# 在 D 盘创建目录（避免 C 盘空间不足）
mkdir D:\vcpkg
cd D:\vcpkg

git clone https://github.com/Microsoft/vcpkg.git .
```

### 2.2 运行引导脚本
```powershell
# 在 PowerShell 中执行
.\bootstrap-vcpkg.bat
```

### 2.3 集成到 Visual Studio
```powershell
.\vcpkg integrate install
```

输出应该显示：
```
Applied user-wide integration for this vcpkg root.
```

### 2.4 设置环境变量
```powershell
# 添加 VCPKG_ROOT 到系统环境变量
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", "D:\vcpkg", "User")
[Environment]::SetEnvironmentVariable("PATH", $env:PATH + ";D:\vcpkg", "User")

# 重新加载环境变量（或重启 PowerShell）
$env:VCPKG_ROOT = "D:\vcpkg"
$env:PATH += ";D:\vcpkg"
```

---

## 步骤 3：安装依赖（关键步骤！约 1-2 小时）

这是减小体积的关键！我们需要**精简版 FFmpeg**。

### 3.1 创建自定义 FFmpeg 配置

创建文件：`D:\vcpkg\ports\ffmpeg\scrcpy-ffmpeg.patch`

```patch
--- a/ports/ffmpeg/portfile.cmake
+++ b/ports/ffmpeg/portfile.cmake
@@ -1,5 +1,20 @@
 # 为 scrcpy 精简的 FFmpeg 配置
 
+# 禁用绝大多数编解码器，只保留 H.264
+set(OPTIONS "${OPTIONS} --disable-everything")
+set(OPTIONS "${OPTIONS} --enable-encoder=libx264,h264_nvenc,h264_amf,h264_qsv")
+set(OPTIONS "${OPTIONS} --enable-decoder=h264")
+set(OPTIONS "${OPTIONS} --enable-parser=h264")
+set(OPTIONS "${OPTIONS} --enable-muxer=mp4,h264,matroska")
+set(OPTIONS "${OPTIONS} --enable-demuxer=h264,matroska")
+set(OPTIONS "${OPTIONS} --enable-protocol=file,pipe")
+set(OPTIONS "${OPTIONS} --disable-network")
+set(OPTIONS "${OPTIONS} --disable-filters")
+set(OPTIONS "${OPTIONS} --disable-bsfs")
+set(OPTIONS "${OPTIONS} --disable-indevs")
+set(OPTIONS "${OPTIONS} --disable-outdevs")
+
 if("${FEATURES}" MATCHES "gpl")
     set(OPTIONS "${OPTIONS} --enable-gpl")
     set(OPTIONS "${OPTIONS} --enable-libx264")
```

### 3.2 安装 SDL2（必需）

```powershell
cd D:\vcpkg

# 安装 SDL2（Release 版本，动态链接）
.\vcpkg install sdl2:x64-windows-release
```

### 3.3 安装精简版 FFmpeg

```powershell
cd D:\vcpkg

# 安装 FFmpeg（只启用核心功能 + H.264）
.\vcpkg install ffmpeg[core,avcodec,avformat,avutil,swresample,swscale,gpl,libx264]:x64-windows-release
```

**注意**：这会编译约 30-60 分钟，取决于你的 CPU。

如果遇到问题，可以先安装完整版测试：
```powershell
# 完整版（更大但保证可用）
.\vcpkg install ffmpeg:x64-windows-release
```

### 3.4 验证安装

```powershell
# 检查安装的 DLL 大小
ls D:\vcpkg\installed\x64-windows-release\bin\avcodec-*.dll
ls D:\vcpkg\installed\x64-windows-release\bin\SDL2.dll
```

**关键指标**：
- `avcodec` 应该 < 10MB（精简版）或 ~15MB（完整版）
- 原版 MinGW 版本是 19MB，MSVC 应该更小

---

## 步骤 4：配置 meson 构建（约 5 分钟）

### 4.1 安装 Python 和 meson

如果还没安装：
```powershell
# 下载 Python 3.11+ https://www.python.org/downloads/
# 安装时勾选 "Add Python to PATH"

# 安装 meson 和 ninja
pip install meson ninja
```

### 4.2 配置环境变量

```powershell
# 设置 PKG_CONFIG_PATH 指向 vcpkg
$env:PKG_CONFIG_PATH = "D:\vcpkg\installed\x64-windows-release\lib\pkgconfig"
$env:PATH = "D:\vcpkg\installed\x64-windows-release\bin;$env:PATH"

# 验证
pkg-config --modversion libavcodec
# 应该输出版本号，如 60.x.x
```

### 4.3 创建构建目录

```powershell
cd D:\PROJECT\gee_reel_phone_scrcpy

# 清理之前的构建（如果有）
Remove-Item -Recurse -Force build-msvc -ErrorAction SilentlyContinue

# 配置 meson（使用 VS2022 后端）
meson setup build-msvc `
  --backend=vs2022 `
  --pkg-config-path="D:\vcpkg\installed\x64-windows-release\lib\pkgconfig" `
  --buildtype=release `
  -Db_lto=true `
  -Dcompile_server=false `
  -Dportable=true `
  -Dusb=false
```

**参数说明**：
- `--backend=vs2022`: 使用 Visual Studio 2022 项目文件
- `--buildtype=release`: Release 模式（优化）
- `-Db_lto=true`: 启用链接时优化（减小体积）
- `-Dcompile_server=false`: 不编译 Android server（已单独构建）
- `-Dportable=true`: 便携模式
- `-Dusb=false`: 禁用 USB OTG 支持（如果需要可以启用）

### 4.4 验证配置

配置成功后应该看到：
```
Build type:           release
...
Dependencies:
 - sdl2:              YES
 - libavcodec:        YES
 - libavformat:       YES
 - libavutil:         YES
 - libswresample:     YES
```

---

## 步骤 5：编译 scrcpy（约 5-10 分钟）

### 5.1 使用 Visual Studio 编译（推荐）

```powershell
# 打开 Visual Studio 项目
start build-msvc\scrcpy.sln
```

在 Visual Studio 中：
1. 选择 **Release** 配置
2. 选择 **x64** 平台
3. 菜单栏：Build → Build Solution (Ctrl+Shift+B)
4. 等待编译完成

### 5.2 或使用命令行编译

```powershell
cd D:\PROJECT\gee_reel_phone_scrcpy

# 编译
meson compile -C build-msvc

# 或者使用 msbuild
msbuild build-msvc\scrcpy.sln /p:Configuration=Release /p:Platform=x64
```

### 5.3 验证输出

编译成功后，输出文件在：
```
D:\PROJECT\gee_reel_phone_scrcpy\build-msvc\app\scrcpy.exe
```

---

## 步骤 6：打包（约 5 分钟）

### 6.1 创建输出目录

```powershell
cd D:\PROJECT\gee_reel_phone_scrcpy

# 创建目录
New-Item -ItemType Directory -Force -Path dist-msvc

# 清空目录
Remove-Item dist-msvc\* -Recurse -Force -ErrorAction SilentlyContinue
```

### 6.2 复制主程序

```powershell
Copy-Item build-msvc\app\scrcpy.exe dist-msvc\
Copy-Item scrcpy-server dist-msvc\
```

### 6.3 复制依赖 DLL

```powershell
$vcpkgBin = "D:\vcpkg\installed\x64-windows-release\bin"

# 核心依赖（必需）
Copy-Item "$vcpkgBin\SDL2.dll" dist-msvc\

# FFmpeg 依赖
Copy-Item "$vcpkgBin\avcodec-*.dll" dist-msvc\
Copy-Item "$vcpkgBin\avformat-*.dll" dist-msvc\
Copy-Item "$vcpkgBin\avutil-*.dll" dist-msvc\
Copy-Item "$vcpkgBin\swresample-*.dll" dist-msvc\

# 可选：如果启用了 swscale
if (Test-Path "$vcpkgBin\swscale-*.dll") {
    Copy-Item "$vcpkgBin\swscale-*.dll" dist-msvc\
}

# 可选：libx264（如果 FFmpeg 动态链接了它）
if (Test-Path "$vcpkgBin\libx264-*.dll") {
    Copy-Item "$vcpkgBin\libx264-*.dll" dist-msvc\
}

# 可选：USB 支持
if (Test-Path "$vcpkgBin\libusb-*.dll") {
    Copy-Item "$vcpkgBin\libusb-*.dll" dist-msvc\
}
```

### 6.4 复制 ADB

```powershell
# 从原版复制 ADB（MSVC 编译的 scrcpy 也使用相同的 ADB）
Copy-Item "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1\adb.exe" dist-msvc\
Copy-Item "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1\AdbWinApi.dll" dist-msvc\
Copy-Item "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1\AdbWinUsbApi.dll" dist-msvc\
```

### 6.5 复制启动器

```powershell
Copy-Item tools\launcher\scrcpy-launcher.js dist-msvc\
Copy-Item tools\launcher\windows\scrcpy-launcher.cmd dist-msvc\
Copy-Item app\data\icon.png dist-msvc\
```

### 6.6 验证包大小

```powershell
# 查看结果
Get-ChildItem dist-msvc | Select-Object Name, @{N="SizeMB";E={[math]::Round($_.Length/1MB,2)}} | Sort-Object SizeMB -Descending

# 总大小
$totalSize = (Get-ChildItem dist-msvc | Measure-Object -Property Length -Sum).Sum / 1MB
Write-Host "`nTotal size: $([math]::Round($totalSize, 2)) MB" -ForegroundColor Green
```

**预期大小**：
- 精简版 FFmpeg：15-25 MB
- 完整版 FFmpeg：25-35 MB

---

## 步骤 7：测试和验证

### 7.1 基本功能测试

```powershell
cd dist-msvc

# 测试版本
.\scrcpy.exe --version

# 应该输出类似：
# scrcpy 3.3.4 <https://github.com/Genymobile/scrcpy>
# Dependencies:
#  - SDL: 2.28.x / 2.28.x
#  - libavcodec: 60.x.x / 60.x.x
```

### 7.2 测试 TCP 视频流功能

```powershell
# 测试参数是否识别
.\scrcpy.exe --tcp-video=27183 --version

# 如果显示版本号而不是错误，说明功能正常！
```

### 7.3 完整功能测试（需要连接手机）

```powershell
# 连接手机后测试
.\scrcpy.exe -s YOUR_DEVICE_ID --tcp-video=27183 --no-window --no-audio
```

---

## 步骤 8：使用 UPX 压缩（可选，可减小 30-50%）

```powershell
# 下载 UPX
$url = "https://github.com/upx/upx/releases/download/v4.2.4/upx-4.2.4-win64.zip"
Invoke-WebRequest -Uri $url -OutFile "$env:TEMP\upx.zip"
Expand-Archive "$env:TEMP\upx.zip" "$env:TEMP\upx"

$upx = "$env:TEMP\upx\upx-4.2.4-win64\upx.exe"

# 压缩 scrcpy.exe
& $upx -9 dist-msvc\scrcpy.exe

# 压缩大体积 DLL
& $upx -9 dist-msvc\avcodec-*.dll
& $upx -9 dist-msvc\avformat-*.dll

# 查看最终大小
$finalSize = (Get-ChildItem dist-msvc | Measure-Object -Property Length -Sum).Sum / 1MB
Write-Host "Final size after UPX: $([math]::Round($finalSize, 2)) MB" -ForegroundColor Green
```

---

## 故障排除

### 问题 1：meson 配置失败，找不到 FFmpeg

**症状**：
```
Dependency libavcodec not found
```

**解决**：
```powershell
# 确保 PKG_CONFIG_PATH 设置正确
$env:PKG_CONFIG_PATH = "D:\vcpkg\installed\x64-windows-release\lib\pkgconfig"

# 验证
pkg-config --modversion libavcodec

# 如果不存在，重新安装 FFmpeg
.\vcpkg install ffmpeg:x64-windows-release
```

### 问题 2：编译错误，找不到 SDL.h

**症状**：
```
error: SDL.h: No such file or directory
```

**解决**：
```powershell
# 确保 SDL2 已安装
.\vcpkg install sdl2:x64-windows-release

# 检查 include 目录
ls D:\vcpkg\installed\x64-windows-release\include\SDL2\
```

### 问题 3：运行时缺少 DLL

**症状**：
```
The code execution cannot proceed because xxx.dll was not found
```

**解决**：
```powershell
# 使用 Dependencies 工具检查缺失的 DLL
# 下载：https://github.com/lucasg/Dependencies/releases

# 或者手动复制 vcpkg 的所有 DLL
Copy-Item D:\vcpkg\installed\x64-windows-release\bin\*.dll dist-msvc\
```

### 问题 4：TCP 视频流功能不工作

**症状**：`--tcp-video` 参数报错

**解决**：
确认你使用的是**你们修改过的源码**，而不是原版 scrcpy 源码。

---

## 下一步

1. **复制到 Electron 项目**：
   ```powershell
   # 备份旧版本
   Rename-Item D:\PROJECT\studio_frontend\assets\window\scrcpy scrcpy-mingw-backup
   
   # 复制新版本
   Copy-Item -Recurse dist-msvc D:\PROJECT\studio_frontend\assets\window\scrcpy
   ```

2. **测试 Electron 应用**

3. **（可选）优化**：如果还是太大，尝试静态链接 FFmpeg

---

## 预计时间和结果

| 步骤 | 时间 | 结果 |
|------|------|------|
| 安装 VS 2022 | 30-60 分钟 | 开发环境就绪 |
| 安装 vcpkg | 10 分钟 | 包管理器就绪 |
| 安装依赖 | 1-2 小时 | FFmpeg + SDL2 就绪 |
| 编译 scrcpy | 5-10 分钟 | scrcpy.exe 生成 |
| 打包 | 5 分钟 | 20-30 MB 的便携包 |
| **总计** | **2-3 小时** | **从 93MB 降到 20-30MB** |

有任何问题随时问我！
