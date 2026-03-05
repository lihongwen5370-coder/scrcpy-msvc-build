# GitHub Actions 自动构建 MSVC 版 scrcpy

## 方案优势

- ✅ **无需安装 Visual Studio**（节省 8GB+ 空间）
- ✅ **无需本地编译**（节省 2-3 小时）
- ✅ **自动构建**（每次 push 代码自动出包）
- ✅ **云端环境**（Microsoft 官方 Windows 环境，配置完善）
- ✅ **免费**（GitHub Actions 对公开仓库免费）

## 预期结果

| 版本 | 大小 | 构建时间 |
|------|------|----------|
| 当前 MinGW | 93 MB | - |
| **GitHub Actions MSVC** | **20-30 MB** | **10-15 分钟** |

---

## 步骤 1：创建 GitHub 仓库（5 分钟）

### 1.1 在 GitHub 上创建仓库

1. 访问 https://github.com/new
2. 仓库名称：`scrcpy-msvc-build`（或其他名字）
3. 选择 **Public**（公开仓库 Actions 免费）
4. 勾选 **Add a README file**
5. 点击 **Create repository**

### 1.2 上传你的 scrcpy 代码

在本地 PowerShell 中执行：

```powershell
# 进入你的 scrcpy 项目目录
cd D:\PROJECT\gee_reel_phone_scrcpy

# 初始化 git（如果没有）
git init

# 添加 GitHub 仓库作为远程地址（替换 YOUR_USERNAME 为你的 GitHub 用户名）
git remote add origin https://github.com/YOUR_USERNAME/scrcpy-msvc-build.git

# 添加所有文件
git add .

# 提交
git commit -m "Initial commit with custom scrcpy (TCP video streaming support)"

# 推送到 GitHub
git push -u origin main
# 如果是 master 分支：git push -u origin master
```

**注意**：如果推送失败，可能需要先在 GitHub 上创建 Personal Access Token。

---

## 步骤 2：添加 GitHub Actions Workflow（2 分钟）

### 2.1 在本地创建 workflow 文件

我已经为你写好了配置，保存在：
`D:\PROJECT\gee_reel_phone_scrcpy\.github\workflows\build-msvc.yml`

### 2.2 推送到 GitHub

```powershell
cd D:\PROJECT\gee_reel_phone_scrcpy

# 添加 workflow 文件
git add .github\workflows\build-msvc.yml
git commit -m "Add GitHub Actions workflow for MSVC build"
git push
```

---

## 步骤 3：触发构建（自动或手动）

### 方式一：自动触发（推荐）

每次你 push 代码到 main/master 分支，Actions 会自动运行。

### 方式二：手动触发

1. 访问你的 GitHub 仓库页面
2. 点击 **Actions** 标签
3. 左侧选择 **Build Windows MSVC**
4. 点击右侧 **Run workflow** → **Run workflow**

---

## 步骤 4：下载构建产物（10-15 分钟后）

### 4.1 在网页上下载

1. 等待构建完成（显示绿色 ✓）
2. 点击构建记录进入详情页
3. 页面底部 **Artifacts** 部分
4. 点击 **scrcpy-msvc-optimized** 下载 ZIP 文件

### 4.2 使用命令行下载（可选）

```powershell
# 安装 GitHub CLI
winget install GitHub.cli

# 登录
gh auth login

# 下载最新构建产物
cd D:\PROJECT\gee_reel_phone_scrcpy
gh run download --name scrcpy-msvc-optimized --dir dist-msvc
```

---

## 步骤 5：验证和使用

### 5.1 解压并验证

```powershell
# 解压下载的文件
Expand-Archive -Path "path\to\downloaded\scrcpy-msvc-optimized.zip" -DestinationPath D:\temp\scrcpy-test

# 测试
cd D:\temp\scrcpy-test
.\scrcpy.exe --version
.\scrcpy.exe --tcp-video=27183 --version
```

### 5.2 部署到 Electron 项目

```powershell
# 备份旧版本
Rename-Item D:\PROJECT\studio_frontend\assets\window\scrcpy scrcpy-mingw-backup -Force

# 复制新版本
Expand-Archive -Path "path\to\downloaded\scrcpy-msvc-optimized.zip" -DestinationPath D:\PROJECT\studio_frontend\assets\window\scrcpy

# 复制 ADB（从备份或原版）
Copy-Item scrcpy-mingw-backup\adb.exe D:\PROJECT\studio_frontend\assets\window\scrcpy\
Copy-Item scrcpy-mingw-backup\AdbWin*.dll D:\PROJECT\studio_frontend\assets\window\scrcpy\
```

---

## Workflow 配置说明

workflow 文件已经配置好：

1. **触发条件**：
   - 每次 push 到 main/master 分支
   - 手动触发（workflow_dispatch）

2. **构建环境**：
   - Windows Server 2022
   - Visual Studio 2022
   - vcpkg 包管理器

3. **依赖**：
   - SDL2
   - FFmpeg（精简版，只保留 H.264）

4. **输出**：
   - scrcpy.exe（MSVC 编译）
   - 相关 DLL（约 5-6 个）
   - 启动器脚本

---

## 故障排除

### 问题 1：构建失败，找不到 vcpkg

**解决**：workflow 中使用了 GitHub Actions 自带的 vcpkg，无需额外安装。

### 问题 2：FFmpeg 编译时间太长

**正常**：FFmpeg 编译需要 30-60 分钟，这是预期的。vcpkg 缓存可以加速后续构建。

### 问题 3：构建成功但缺少 DLL

**解决**：检查 workflow 的 Package 步骤，确保复制了所有必需的 DLL。

### 问题 4：下载的产物无法运行

**解决**：
1. 确保复制了 ADB 和相关 DLL
2. 检查 Windows 是否安装了 Visual C++ Redistributable

---

## 快速参考

| 操作 | 命令/链接 |
|------|----------|
| 创建仓库 | https://github.com/new |
| 查看 Actions | `https://github.com/YOUR_USERNAME/scrcpy-msvc-build/actions` |
| 手动触发 | Actions → Build Windows MSVC → Run workflow |
| 下载产物 | Actions → 选择运行记录 → Artifacts |

---

## 预计时间线

1. **创建仓库并推送代码**：5 分钟
2. **等待首次构建**：10-15 分钟（FFmpeg 编译较慢）
3. **后续构建**（有缓存）：5-8 分钟
4. **下载并部署**：2 分钟

**总计：约 20 分钟获得 20MB 的 MSVC 版本！**

---

有任何问题随时问我！
