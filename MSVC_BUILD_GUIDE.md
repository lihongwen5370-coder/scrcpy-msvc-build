# 使用 Visual Studio 编译 scrcpy（推荐方案）

## 方案优势

| 对比项 | MinGW | Visual Studio |
|-------|-------|---------------|
| 最终大小 | 93 MB | **15-20 MB** |
| 依赖方式 | 自带 200+ DLL | 系统库 |
| 与原版兼容性 | 差 | **完全一致** |
| 分发难度 | 简单（全自带） | 需安装 VC++ Redist |

## 方案一：使用 GitHub Actions（最简单，推荐）

scrcpy 官方使用 GitHub Actions 编译 Windows 版本，我们可以复用：

### 1. Fork scrcpy 仓库并启用 GitHub Actions

### 2. 修改 workflow 添加自定义构建
`.github/workflows/build.yml`:

```yaml
name: Build Windows MSVC

on: [push, workflow_dispatch]

jobs:
  build-windows:
    runs-on: windows-latest
    steps:
      - uses: actions/checkout@v3
      
      - name: Setup MSVC
        uses: ilammy/msvc-dev-cmd@v1
        
      - name: Install dependencies
        run: |
          # 使用 vcpkg 安装依赖
          vcpkg install sdl2:x64-windows
          vcpkg install ffmpeg[avcodec,avformat,avutil,swresample]:x64-windows
          
      - name: Build
        run: |
          meson setup build --backend=vs2022 `
            --pkg-config-path="$env:VCPKG_ROOT\installed\x64-windows\lib\pkgconfig" `
            -Dcompile_server=false
          meson compile -C build
          
      - name: Package
        run: |
          # 收集依赖
          python scripts/package-windows.py build dist
          
      - uses: actions/upload-artifact@v3
        with:
          name: scrcpy-msvc
          path: dist/
```

### 3. 下载构建产物
约 **15-20 MB**，与官方版本大小相当。

---

## 方案二：本地 Visual Studio 编译

### 环境准备

1. **安装 Visual Studio 2022**
   - 选择 "Desktop development with C++" 工作负载

2. **安装 vcpkg**
   ```powershell
   git clone https://github.com/Microsoft/vcpkg.git C:\vcpkg
   cd C:\vcpkg
   .\bootstrap-vcpkg.bat
   .\vcpkg integrate install
   ```

3. **安装依赖**
   ```powershell
   # 基本依赖
   .\vcpkg install sdl2:x64-windows-static
   .\vcpkg install ffmpeg[avcodec,avformat,avutil,swresample]:x64-windows-static
   
   # 可选：USB 支持
   .\vcpkg install libusb:x64-windows-static
   ```

### 编译步骤

```powershell
# 1. 进入 scrcpy 目录
cd D:\PROJECT\gee_reel_phone_scrcpy

# 2. 设置环境变量
$env:PKG_CONFIG_PATH = "C:\vcpkg\installed\x64-windows-static\lib\pkgconfig"

# 3. 配置 meson
meson setup build-msvc `
  --backend=vs2022 `
  --pkg-config-path="$env:PKG_CONFIG_PATH" `
  -Dcompile_server=false `
  -Dportable=true

# 4. 编译
meson compile -C build-msvc

# 5. 输出目录
# build-msvc\app\scrcpy.exe
```

### 打包

```powershell
# 复制必要的 DLL（比 MinGW 少很多！）
New-Item -ItemType Directory -Force -Path dist
Copy-Item build-msvc\app\scrcpy.exe dist\
Copy-Item build-msvc\app\scrcpy-server dist\
Copy-Item C:\vcpkg\installed\x64-windows-static\bin\SDL2.dll dist\

# FFmpeg DLL（vcpkg 版本，已精简）
Copy-Item C:\vcpkg\installed\x64-windows-static\bin\avcodec-*.dll dist\
Copy-Item C:\vcpkg\installed\x64-windows-static\bin\avformat-*.dll dist\
Copy-Item C:\vcpkg\installed\x64-windows-static\bin\avutil-*.dll dist\
Copy-Item C:\vcpkg\installed\x64-windows-static\bin\swresample-*.dll dist\

# 结果：约 15-20 MB
```

---

## 方案三：混合方案（最快实现）

使用原版 scrcpy 的可执行文件 + 我们的 server

### 原理
scrcpy 分为两部分：
1. **Client** (`scrcpy.exe`) - 控制端，处理显示和输入
2. **Server** (`scrcpy-server`) - Android 端，处理录屏

**TCP 视频流功能主要在 Server 端实现！**

### 操作步骤

```powershell
# 1. 使用原版 scrcpy.exe（MSVC 编译，6.9MB）
Copy-Item "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1\scrcpy.exe" `
  "D:\PROJECT\studio_frontend\assets\window\scrcpy\scrcpy.exe" -Force

# 2. 使用我们编译的 scrcpy-server（包含 TCP 视频流支持）
# 保持不变

# 3. 复制原版的依赖 DLL
$originalDir = "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1"
$targetDir = "D:\PROJECT\studio_frontend\assets\window\scrcpy"

# 只保留原版的 DLL
Copy-Item "$originalDir\SDL2.dll" $targetDir -Force
Copy-Item "$originalDir\avcodec-61.dll" $targetDir -Force
Copy-Item "$originalDir\avformat-61.dll" $targetDir -Force
Copy-Item "$originalDir\avutil-59.dll" $targetDir -Force
Copy-Item "$originalDir\swresample-5.dll" $targetDir -Force
Copy-Item "$originalDir\libusb-1.0.dll" $targetDir -Force

# 4. 删除 MinGW 版本的文件
Remove-Item "$targetDir\*-62.dll" -Force -ErrorAction SilentlyContinue
Remove-Item "$targetDir\avutil-60.dll" -Force -ErrorAction SilentlyContinue
Remove-Item "$targetDir\swresample-6.dll" -Force -ErrorAction SilentlyContinue
Remove-Item "$targetDir\lib*.dll" -Force -ErrorAction SilentlyContinue
```

### 测试结果

```powershell
# 测试原版 scrcpy 是否支持 --tcp-video
cd "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1"
.\scrcpy.exe --help 2>&1 | findstr "tcp-video"
```

**关键问题**：原版 scrcpy v3.1 **可能不支持** `--tcp-video`，因为这是你们自定义的功能！

---

## 方案对比

| 方案 | 大小 | 难度 | 可行性 | 推荐度 |
|------|------|------|--------|--------|
| 当前 MinGW | 93 MB | 低 | ✅ | ⭐⭐ |
| GitHub Actions | 15 MB | 中 | ✅ | ⭐⭐⭐⭐⭐ |
| 本地 VS 编译 | 15 MB | 高 | 🔧 | ⭐⭐⭐⭐ |
| 混合方案 | 15 MB | 低 | ❓ 需测试 | ⭐⭐⭐ |

---

## 推荐行动计划

### 第一步：测试混合方案（5分钟）

```powershell
# 测试原版是否支持 tcp-video
& "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1\scrcpy.exe" --tcp-video=27183 --version 2>&1
```

- 如果显示版本号 → ✅ 支持，直接用原版 Client
- 如果报错 → ❌ 不支持，需要重新编译

### 第二步：根据测试结果选择

**如果原版支持：**
- 使用原版 scrcpy.exe + 原版 DLL
- 仅替换 scrcpy-server 为我们的版本
- 结果：约 **15 MB**

**如果原版不支持：**
- 方案 A：接受 93MB 的 MinGW 版本（立即可用）
- 方案 B：设置 GitHub Actions 自动构建 MSVC 版本（投资时间，长期受益）

---

## 快速测试脚本

```powershell
# test-hybrid.ps1

$originalDir = "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1"
$targetDir = "D:\PROJECT\studio_frontend\assets\window\scrcpy"

Write-Host "=== Testing Hybrid Approach ===" -ForegroundColor Green

# 测试原版是否支持 tcp-video
Write-Host "`n1. Testing if original scrcpy supports --tcp-video..."
$proc = Start-Process -FilePath "$originalDir\scrcpy.exe" `
  -ArgumentList "--tcp-video=27183", "--version" `
  -PassThru -Wait -WindowStyle Hidden `
  -RedirectStandardOutput "$env:TEMP\test_out.txt" `
  -RedirectStandardError "$env:TEMP\test_err.txt"

$output = Get-Content "$env:TEMP\test_out.txt" -ErrorAction Ignore
$error = Get-Content "$env:TEMP\test_err.txt" -ErrorAction Ignore

if ($proc.ExitCode -eq 0 -and $output -match "scrcpy") {
    Write-Host "   ✅ Original scrcpy supports --tcp-video!" -ForegroundColor Green
    Write-Host "   Output: $output"
    
    # 可以安全使用混合方案
    Write-Host "`n2. Creating optimized package..."
    
    # 备份当前版本
    Rename-Item $targetDir "${targetDir}_mingw_backup" -Force
    New-Item -ItemType Directory -Force -Path $targetDir
    
    # 复制原版文件
    Copy-Item "$originalDir\scrcpy.exe" $targetDir
    Copy-Item "$originalDir\*.dll" $targetDir
    Copy-Item "$originalDir\adb.exe" $targetDir
    Copy-Item "$originalDir\AdbWin*.dll" $targetDir
    
    # 使用我们的 server
    Copy-Item "${targetDir}_mingw_backup\scrcpy-server" $targetDir
    
    # 复制启动器
    Copy-Item "${targetDir}_mingw_backup\scrcpy-launcher.*" $targetDir
    Copy-Item "${targetDir}_mingw_backup\icon.png" $targetDir
    
    # 查看结果
    $size = (Get-ChildItem $targetDir | Measure-Object -Property Length -Sum).Sum / 1MB
    Write-Host "`n   ✅ Optimized package created!" -ForegroundColor Green
    Write-Host "   Size: $([math]::Round($size, 2)) MB"
    
} else {
    Write-Host "   ❌ Original scrcpy does NOT support --tcp-video" -ForegroundColor Red
    Write-Host "   Error: $error"
    Write-Host "`n   Must use MinGW build (93MB) or set up MSVC build"
}
```

你想先运行这个测试吗？这样可以确定是否能直接用原版的 scrcpy.exe。
