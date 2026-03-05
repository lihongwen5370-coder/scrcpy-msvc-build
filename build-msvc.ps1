# Visual Studio 2022 编译 scrcpy 自动化脚本
# 使用方法：以管理员权限运行 PowerShell，然后执行此脚本

param(
    [switch]$SkipVSCheck,
    [switch]$SkipVcpkg,
    [switch]$SkipBuild,
    [switch]$FullFFmpeg  # 使用完整版 FFmpeg（更大但更稳定）
)

$ErrorActionPreference = "Stop"

# 颜色输出
function Write-Info($msg) { Write-Host "[INFO] $msg" -ForegroundColor Cyan }
function Write-Success($msg) { Write-Host "[OK] $msg" -ForegroundColor Green }
function Write-Warning($msg) { Write-Host "[WARN] $msg" -ForegroundColor Yellow }
function Write-Error($msg) { Write-Host "[ERROR] $msg" -ForegroundColor Red }

# 检查管理员权限
if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Error "请以管理员权限运行此脚本"
    exit 1
}

$VCPKG_ROOT = "D:\vcpkg"
$PROJECT_ROOT = "D:\PROJECT\gee_reel_phone_scrcpy"

# ========== 步骤 1: 检查 Visual Studio ==========
if (-not $SkipVSCheck) {
    Write-Info "检查 Visual Studio 2022..."
    
    $vsPath = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    
    if (-not $vsPath) {
        Write-Error "未找到 Visual Studio 2022，请先安装"
        Write-Info "下载地址: https://visualstudio.microsoft.com/"
        Write-Info "安装时选择: 使用 C++ 的桌面开发"
        exit 1
    }
    
    Write-Success "找到 Visual Studio: $vsPath"
}

# ========== 步骤 2: 安装/更新 vcpkg ==========
if (-not $SkipVcpkg) {
    Write-Info "设置 vcpkg..."
    
    if (-not (Test-Path $VCPKG_ROOT)) {
        Write-Info "克隆 vcpkg..."
        mkdir -Force (Split-Path $VCPKG_ROOT)
        git clone https://github.com/Microsoft/vcpkg.git $VCPKG_ROOT
    }
    
    cd $VCPKG_ROOT
    
    if (-not (Test-Path ".\vcpkg.exe")) {
        Write-Info "引导 vcpkg..."
        .\bootstrap-vcpkg.bat
    }
    
    Write-Info "集成 vcpkg 到 Visual Studio..."
    .\vcpkg integrate install
    
    # 设置环境变量
    [Environment]::SetEnvironmentVariable("VCPKG_ROOT", $VCPKG_ROOT, "User")
    $env:VCPKG_ROOT = $VCPKG_ROOT
    
    Write-Success "vcpkg 就绪"
}

# ========== 步骤 3: 安装依赖 ==========
Write-Info "安装依赖（这可能需要 30-60 分钟）..."

cd $VCPKG_ROOT

# 安装 SDL2
Write-Info "安装 SDL2..."
.\vcpkg install sdl2:x64-windows-release

# 安装 FFmpeg（精简版或完整版）
if ($FullFFmpeg) {
    Write-Info "安装完整版 FFmpeg（较大）..."
    .\vcpkg install ffmpeg:x64-windows-release
} else {
    Write-Info "安装精简版 FFmpeg（只保留核心 + H.264）..."
    .\vcpkg install ffmpeg[core,avcodec,avformat,avutil,swresample,swscale,gpl,libx264]:x64-windows-release
}

Write-Success "依赖安装完成"

# 显示 FFmpeg 大小
$ffmpegSize = (Get-Item "$VCPKG_ROOT\installed\x64-windows-release\bin\avcodec-*.dll").Length / 1MB
Write-Info "FFmpeg avcodec 大小: $([math]::Round($ffmpegSize, 2)) MB"

if ($ffmpegSize -gt 20) {
    Write-Warning "FFmpeg 较大 ($([math]::Round($ffmpegSize, 2)) MB)，建议使用精简版"
}

# ========== 步骤 4: 编译 scrcpy ==========
if (-not $SkipBuild) {
    Write-Info "编译 scrcpy..."
    
    cd $PROJECT_ROOT
    
    # 设置环境变量
    $env:PKG_CONFIG_PATH = "$VCPKG_ROOT\installed\x64-windows-release\lib\pkgconfig"
    $env:PATH = "$VCPKG_ROOT\installed\x64-windows-release\bin;$env:PATH"
    
    # 清理旧构建
    if (Test-Path "build-msvc") {
        Write-Info "清理旧构建..."
        Remove-Item -Recurse -Force build-msvc
    }
    
    # 配置 meson
    Write-Info "配置 meson..."
    meson setup build-msvc `
        --backend=vs2022 `
        --pkg-config-path="$VCPKG_ROOT\installed\x64-windows-release\lib\pkgconfig" `
        --buildtype=release `
        -Db_lto=true `
        -Dcompile_server=false `
        -Dportable=true `
        -Dusb=false
    
    if ($LASTEXITCODE -ne 0) {
        Write-Error "meson 配置失败"
        exit 1
    }
    
    # 编译
    Write-Info "开始编译..."
    meson compile -C build-msvc
    
    if ($LASTEXITCODE -ne 0) {
        Write-Error "编译失败"
        exit 1
    }
    
    Write-Success "编译完成"
}

# ========== 步骤 5: 打包 ==========
Write-Info "打包..."

cd $PROJECT_ROOT

# 创建目录
New-Item -ItemType Directory -Force -Path dist-msvc | Out-Null
Remove-Item dist-msvc\* -Recurse -Force -ErrorAction SilentlyContinue

# 复制主程序
Copy-Item build-msvc\app\scrcpy.exe dist-msvc\
Copy-Item scrcpy-server dist-msvc\

# 复制依赖
$vcpkgBin = "$VCPKG_ROOT\installed\x64-windows-release\bin"
Copy-Item "$vcpkgBin\SDL2.dll" dist-msvc\
Copy-Item "$vcpkgBin\avcodec-*.dll" dist-msvc\
Copy-Item "$vcpkgBin\avformat-*.dll" dist-msvc\
Copy-Item "$vcpkgBin\avutil-*.dll" dist-msvc\
Copy-Item "$vcpkgBin\swresample-*.dll" dist-msvc\

# 复制可选依赖
@("swscale", "libx264", "libusb") | ForEach-Object {
    $dlls = Get-Item "$vcpkgBin\$_*.dll" -ErrorAction SilentlyContinue
    if ($dlls) {
        Copy-Item $dlls dist-msvc\
    }
}

# 复制 ADB（从原版）
$originalDir = "C:\Users\lihong_wen\Downloads\scrcpy-win64-v3.1\scrcpy-win64-v3.1"
if (Test-Path $originalDir) {
    Copy-Item "$originalDir\adb.exe" dist-msvc\
    Copy-Item "$originalDir\AdbWinApi.dll" dist-msvc\
    Copy-Item "$originalDir\AdbWinUsbApi.dll" dist-msvc\
} else {
    Write-Warning "未找到原版 scrcpy ADB，请手动复制"
}

# 复制启动器
Copy-Item tools\launcher\scrcpy-launcher.js dist-msvc\
Copy-Item tools\launcher\windows\scrcpy-launcher.cmd dist-msvc\
Copy-Item app\data\icon.png dist-msvc\

# ========== 步骤 6: 验证和统计 ==========
Write-Info "验证..."

cd dist-msvc

# 测试
$proc = Start-Process -FilePath ".\scrcpy.exe" -ArgumentList "--version" -PassThru -Wait -WindowStyle Hidden -RedirectStandardOutput "$env:TEMP\scrcpy_test.txt" -RedirectStandardError "$env:TEMP\scrcpy_test_err.txt"

if ($proc.ExitCode -eq 0) {
    Write-Success "验证通过！"
    Get-Content "$env:TEMP\scrcpy_test.txt" | Select-Object -First 5
} else {
    Write-Error "验证失败"
    Get-Content "$env:TEMP\scrcpy_test_err.txt"
}

# 统计
$files = Get-ChildItem .
$totalSize = ($files | Measure-Object -Property Length -Sum).Sum / 1MB
$dllCount = (Get-ChildItem *.dll).Count

Write-Host "`n========== 构建结果 ==========" -ForegroundColor Green
Write-Host "输出目录: $PWD" -ForegroundColor Cyan
Write-Host "文件数: $($files.Count)" -ForegroundColor Cyan
Write-Host "DLL 数: $dllCount" -ForegroundColor Cyan
Write-Host "总大小: $([math]::Round($totalSize, 2)) MB" -ForegroundColor Green
Write-Host "==============================`n" -ForegroundColor Green

# 与原版的对比
Write-Host "对比:" -ForegroundColor Yellow
Write-Host "  原版 (MinGW): 93 MB, 200+ DLLs" -ForegroundColor Gray
Write-Host "  MSVC 版本: $([math]::Round($totalSize, 2)) MB, $dllCount DLLs" -ForegroundColor $(if ($totalSize -lt 50) { "Green" } else { "Yellow" })

Write-Host "`n下一步:" -ForegroundColor Cyan
Write-Host "  1. 测试功能: .\scrcpy.exe --tcp-video=27183 --version" -ForegroundColor White
Write-Host "  2. 复制到 Electron: Copy-Item -Recurse dist-msvc D:\PROJECT\studio_frontend\assets\window\scrcpy" -ForegroundColor White
