# GitHub Actions 设置助手
# 自动完成创建仓库、推送代码、触发构建

param(
    [Parameter(Mandatory=$true)]
    [string]$GitHubUsername,
    
    [string]$RepoName = "scrcpy-msvc-build",
    [string]$GitHubEmail = "your-email@example.com"
)

$ErrorActionPreference = "Stop"

function Write-Step($n, $total, $msg) {
    Write-Host "`n[$n/$total] $msg" -ForegroundColor Cyan
}

function Write-Ok($msg) { Write-Host "  ✓ $msg" -ForegroundColor Green }
function Write-Info($msg) { Write-Host "  ℹ $msg" -ForegroundColor Yellow }

# ========== 步骤 0：检查环境 ==========
Write-Step 0 5 "检查环境"

# 检查 git
if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    Write-Error "git 未安装，请先安装 Git for Windows: https://git-scm.com/download/win"
    exit 1
}
Write-Ok "git 已安装"

# 检查 GitHub CLI（可选）
$hasGh = Get-Command gh -ErrorAction SilentlyContinue
if ($hasGh) {
    Write-Ok "GitHub CLI 已安装"
} else {
    Write-Info "GitHub CLI 未安装（可选，用于命令行操作）"
    Write-Info "下载地址: https://cli.github.com/"
}

# ========== 步骤 1：配置 Git ==========
Write-Step 1 5 "配置 Git"

cd D:\PROJECT\gee_reel_phone_scrcpy

git config user.name $GitHubUsername 2>$null
git config user.email $GitHubEmail 2>$null
Write-Ok "Git 用户配置完成"

# ========== 步骤 2：初始化仓库 ==========
Write-Step 2 5 "初始化 Git 仓库"

if (-not (Test-Path .git)) {
    git init
    Write-Ok "Git 仓库初始化完成"
} else {
    Write-Ok "Git 仓库已存在"
}

# ========== 步骤 3：添加 GitHub 远程 ==========
Write-Step 3 5 "配置 GitHub 远程仓库"

$repoUrl = "https://github.com/$GitHubUsername/$RepoName.git"

# 检查是否已有远程
$remotes = git remote -v 2>$null
if ($remotes -match "origin") {
    git remote remove origin
}

git remote add origin $repoUrl
Write-Ok "远程仓库已添加: $repoUrl"

# ========== 步骤 4：推送代码 ==========
Write-Step 4 5 "推送代码到 GitHub"

Write-Info "添加文件..."
git add .

try {
    git commit -m "Initial commit with custom scrcpy (TCP video streaming support)" 2>$null
    Write-Ok "代码已提交"
} catch {
    Write-Info "没有新文件需要提交"
}

Write-Info "推送到 GitHub..."
try {
    git push -u origin HEAD:main 2>&1 | Out-Null
    Write-Ok "代码已推送到 main 分支"
} catch {
    try {
        git push -u origin HEAD:master 2>&1 | Out-Null
        Write-Ok "代码已推送到 master 分支"
    } catch {
        Write-Error "推送失败，请检查:"
        Write-Host "  1. GitHub 仓库是否已创建: https://github.com/new" -ForegroundColor Yellow
        Write-Host "  2. 仓库名称是否为: $RepoName" -ForegroundColor Yellow
        Write-Host "  3. 是否有推送权限（需要 Personal Access Token）" -ForegroundColor Yellow
        exit 1
    }
}

# ========== 步骤 5：显示后续步骤 ==========
Write-Step 5 5 "完成！后续步骤"

Write-Host "`n✅ 代码已成功推送到 GitHub！" -ForegroundColor Green
Write-Host "`n下一步操作:" -ForegroundColor Cyan
Write-Host "  1. 访问 GitHub 仓库:" -ForegroundColor White
Write-Host "     https://github.com/$GitHubUsername/$RepoName" -ForegroundColor Blue
Write-Host "`n  2. 点击 'Actions' 标签页查看构建状态" -ForegroundColor White
Write-Host "`n  3. 等待构建完成（约 10-15 分钟）" -ForegroundColor White
Write-Host "`n  4. 下载构建产物:" -ForegroundColor White
Write-Host "     Actions → 选择运行记录 → Artifacts → scrcpy-msvc-optimized" -ForegroundColor Blue

if ($hasGh) {
    Write-Host "`n  或使用命令行查看状态:" -ForegroundColor White
    Write-Host "     gh run list --repo $GitHubUsername/$RepoName" -ForegroundColor Blue
}

Write-Host "`n⚠️  注意:" -ForegroundColor Yellow
Write-Host "   首次构建需要编译 FFmpeg，可能需要 10-15 分钟" -ForegroundColor Yellow
Write-Host "   后续构建会使用缓存，约 5-8 分钟" -ForegroundColor Yellow

Write-Host "`n💡 提示:" -ForegroundColor Cyan
Write-Host "   如果构建失败，可以在 GitHub 页面的 Actions 标签中查看详细日志" -ForegroundColor Gray
