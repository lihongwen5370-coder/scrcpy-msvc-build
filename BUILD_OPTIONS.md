# 减小体积的三种方案

## 当前情况

- **MinGW 版本**: 93 MB (可用，太大)
- **目标**: 15-20 MB (与官方原版相当)

---

## 方案 1: GitHub Actions 自动构建（推荐 ⭐⭐⭐⭐⭐）

**时间**: 30 分钟设置 + 10 分钟构建
**结果**: 自动获得 20 MB 的 MSVC 版本
**维护**: 零成本（每次 push 自动构建）

### 操作步骤

1. **在 GitHub 上 Fork 你们的 scrcpy 仓库**

2. **添加上述 workflow 文件**:
   ```bash
   mkdir -p .github/workflows
   # 将上面的 build-msvc.yml 复制进去
   ```

3. **提交并 push**:
   ```bash
   git add .github/workflows/build-msvc.yml
   git commit -m "Add MSVC build workflow"
   git push
   ```

4. **在 GitHub 网页上**:
   - 进入 Actions 标签
   - 选择 "Build Windows MSVC"
   - 点击 "Run workflow"

5. **下载产物**:
   - 约 10 分钟后
   - 在 Actions 页面下载 `scrcpy-msvc-optimized` artifact
   - 大小约 **20 MB**

---

## 方案 2: 本地 Visual Studio 编译（适合开发）

**时间**: 2-3 小时（首次设置）
**结果**: 本地获得 20 MB 版本
**难度**: 中等

### 步骤 1: 安装 Visual Studio 2022

下载: https://visualstudio.microsoft.com/

安装时选择：
- [x] Desktop development with C++
- [x] Windows 11 SDK
- [x] MSVC v143 - VS 2022 C++ x64/x86 build tools

### 步骤 2: 安装 vcpkg

```powershell
# 在 D: 盘安装（避免 C 盘空间不足）
git clone https://github.com/Microsoft/vcpkg.git D:\vcpkg
cd D:\vcpkg
.\bootstrap-vcpkg.bat
.\vcpkg integrate install

# 添加环境变量
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", "D:\vcpkg", "User")
```

### 步骤 3: 安装依赖（关键！精简版）

```powershell
cd D:\vcpkg

# 安装 SDL2（必需）
.\vcpkg install sdl2:x64-windows-release

# 安装精简版 FFmpeg（只保留 H.264，这是关键！）
# 通过自定义 triplet 文件控制
```

**创建自定义 triplet** (`D:\vcpkg\triplets\community\x64-windows-scrcpy.cmake`):

```cmake
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)

# FFmpeg 精简选项
set(FFMPEG_OPTIONS 
    --disable-everything
    --enable-encoder=libx264,h264_nvenc,h264_amf
    --enable-decoder=h264
    --enable-muxer=mp4,h264
    --enable-demuxer=h264,matroska
    --enable-parser=h264
    --enable-protocol=file,pipe
    --disable-network
    --disable-filters
    --disable-bsfs
    --disable-indevs
    --disable-outdevs
    --disable-postproc
    --enable-gpl
    --enable-libx264
)
```

然后安装：
```powershell
.\vcpkg install ffmpeg[core,avcodec,avformat,avutil,swresample]:x64-windows-release --overlay-triplets=./triplets/community
```

### 步骤 4: 编译 scrcpy

```powershell
cd D:\PROJECT\gee_reel_phone_scrcpy

# 设置环境
$env:PKG_CONFIG_PATH = "D:\vcpkg\installed\x64-windows-release\lib\pkgconfig"
$env:PATH = "D:\vcpkg\installed\x64-windows-release\bin;$env:PATH"

# 配置（使用 VS2022）
meson setup build-msvc `
  --backend=vs2022 `
  --pkg-config-path="D:\vcpkg\installed\x64-windows-release\lib\pkgconfig" `
  --buildtype=release `
  -Db_lto=true `
  -Dcompile_server=false

# 打开 VS 项目（可选，用于调试）
start build-msvc\scrcpy.sln

# 或者命令行编译
meson compile -C build-msvc
```

### 步骤 5: 打包

```powershell
New-Item -ItemType Directory -Force -Path dist-msvc

# 主程序
Copy-Item build-msvc\app\scrcpy.exe dist-msvc\
Copy-Item scrcpy-server dist-msvc\

# 依赖 DLL（只有 5-6 个！）
Copy-Item D:\vcpkg\installed\x64-windows-release\bin\SDL2.dll dist-msvc\
Copy-Item D:\vcpkg\installed\x64-windows-release\bin\avcodec-*.dll dist-msvc\
Copy-Item D:\vcpkg\installed\x64-windows-release\bin\avformat-*.dll dist-msvc\
Copy-Item D:\vcpkg\installed\x64-windows-release\bin\avutil-*.dll dist-msvc\
Copy-Item D:\vcpkg\installed\x64-windows-release\bin\swresample-*.dll dist-msvc\

# 启动器
Copy-Item tools\launcher\scrcpy-launcher.js dist-msvc\
Copy-Item tools\launcher\windows\scrcpy-launcher.cmd dist-msvc\

# 结果：约 20 MB
Get-ChildItem dist-msvc | Measure-Object -Property Length -Sum
```

---

## 方案 3: 静态链接（最小体积 ⭐⭐⭐⭐⭐）

**时间**: 4-5 小时
**结果**: 单文件 scrcpy.exe (~10 MB)
**难度**: 高

### 目标
生成单个 `scrcpy.exe` 文件，不需要任何 DLL！

### 步骤

```powershell
# 1. 安装静态库
.\vcpkg install sdl2:x64-windows-static
.\vcpkg install ffmpeg[core,avcodec,avformat,avutil,swresample]:x64-windows-static

# 2. 配置 meson 使用静态链接
meson setup build-static `
  --pkg-config-path="D:\vcpkg\installed\x64-windows-static\lib\pkgconfig" `
  --buildtype=release `
  -Ddefault_library=static `
  -Dcompile_server=false

# 3. 编译
meson compile -C build-static

# 4. 使用 UPX 压缩
upx -9 build-static\app\scrcpy.exe

# 结果：单文件，约 10-15 MB
```

**注意**: 静态链接 FFmpeg 可能有许可证问题（GPL/LGPL），需要遵守开源协议。

---

## 方案对比

| 方案 | 大小 | 文件数 | DLL 数 | 难度 | 时间 |
|------|------|--------|--------|------|------|
| 当前 MinGW | 93 MB | 211 | 200 | - | - |
| GitHub Actions | 20 MB | ~15 | ~6 | 低 | 40 分钟 |
| 本地 VS | 20 MB | ~15 | ~6 | 中 | 2-3 小时 |
| 静态链接 | 15 MB | 1 | 0 | 高 | 4-5 小时 |

---

## 推荐

### 如果你是开发者（经常修改代码）
→ **方案 2**: 本地 Visual Studio，调试方便

### 如果你只是需要构建产物
→ **方案 1**: GitHub Actions，设置一次，永久受益

### 如果你追求极致小体积
→ **方案 3**: 静态链接，但需要解决许可证问题

---

## 立即可做的测试

在决定投入时间之前，可以先验证可行性：

```powershell
# 测试 vcpkg 的 FFmpeg 大小
.\vcpkg install ffmpeg:x64-windows-release
ls D:\vcpkg\installed\x64-windows-release\bin\*.dll

# 如果 avcodec 小于 10MB，说明精简成功！
```

如果 avcodec 还是很大（>15MB），需要自定义 FFmpeg 编译选项。
