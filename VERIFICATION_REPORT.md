# scrcpy Windows Build Verification Report

## 日期: 2026-03-05
## 版本: 3.3.4
## 目标: studio_frontend Electron 应用集成

---

## 1. 代码功能验证 ✅

### 1.1 TCP 视频流功能
**文件:** `app/src/video_stream_sink_tcp.c` 和 `app/src/video_stream_sink_tcp.h`

- ✅ 实现了 TCP 视频流输出
- ✅ 支持分帧协议 (magic + type + flags + pts + length + payload)
- ✅ 支持 META 包 (类型 0x02) 发送视频元数据 (codec, width, height)
- ✅ 支持 VIDEO_FRAME 包 (类型 0x01) 发送 H.264 Annex-B 视频帧
- ✅ 支持关键帧标记、配置包 (SPS/PPS)、 discontinuity 标记、EOS 标记
- ✅ 监听 127.0.0.1 (localhost) 保证安全性
- ✅ 支持多客户端同时连接

### 1.2 TCP 控制协议功能
**文件:** `app/src/control_tcp.c` 和 `app/src/control_tcp.h`

- ✅ 实现了 TCP 控制协议服务器
- ✅ 支持注入按键 (CONTROL_MSG_INJECT_KEYCODE = 0)
- ✅ 支持注入触摸事件 (CONTROL_MSG_INJECT_TOUCH_EVENT = 2)
- ✅ 支持请求关键帧 (CONTROL_MSG_REQUEST_KEYFRAME = 18)
- ✅ 监听 127.0.0.1 (localhost) 保证安全性
- ✅ 二进制协议，大端序

### 1.3 命令行选项支持
**文件:** `app/src/cli.c` 和 `app/src/options.h`

| 选项 | 代码行号 | 说明 |
|------|---------|------|
| `--tcp-video=<port>` | cli.c:2718-2725 | 启用 TCP 视频流并指定端口 |
| `--control-tcp=<port>` | cli.c:2528-2540 | 启用 TCP 控制协议并指定端口 |
| `--scid=<hex>` | cli.c:2522-2526 | 设置会话 ID |
| `--no-window` | cli.c:2993 | 隐藏视频窗口 |
| `--no-audio` | 已有 | 禁用音频 |
| `--max-fps=<fps>` | 已有 | 限制帧率 |
| `--video-bit-rate=<rate>` | 已有 | 设置视频比特率 |
| `--max-size=<size>` | 已有 | 设置最大视频尺寸 |
| `--stay-awake` | 已有 | 保持设备唤醒 |
| `--turn-screen-off` | 已有 | 关闭设备屏幕 |

### 1.4 Electron/Node.js 兼容性
**文件:** `tools/launcher/scrcpy-launcher.js`

- ✅ 支持 Windows 平台 (`isWindows = process.platform === 'win32'`)
- ✅ 自动查找 `scrcpy.exe`
- ✅ 支持参数透传
- ✅ 支持 `windowsHide: true` 隐藏控制台窗口

---

## 2. 构建验证

### 2.1 编译文件
**目录:** `build-win64/app/`

| 文件 | 大小 | 说明 |
|------|------|------|
| `scrcpy.exe` | 792,771 bytes | Windows 可执行文件 |
| `scrcpy.exe.p/src_video_stream_sink_tcp.c.obj` | - | TCP 视频流目标文件 |
| `scrcpy.exe.p/src_control_tcp.c.obj` | - | TCP 控制目标文件 |

### 2.2 Android 服务器
**文件:** `scrcpy-server`

- 大小: 92,224 bytes
- 版本: 3.3.4
- 通过 Gradle 构建: `server/build/outputs/apk/release/server-release.apk` (重命名)

---

## 3. Windows 发行包内容

**目标目录:** `D:\PROJECT\studio_frontend\assets\window\scrcpy`

### 3.1 可执行文件
- ✅ `scrcpy.exe` - 主程序 (v3.3.4 自定义构建)
- ✅ `scrcpy-server` - Android 服务器组件
- ✅ `adb.exe` - Android Debug Bridge
- ✅ `scrcpy-launcher.cmd` - Windows 启动器批处理脚本
- ✅ `scrcpy-launcher.js` - Node.js 启动器脚本

### 3.2 批处理/脚本文件
- ✅ `scrcpy-console.bat` - 控制台模式启动
- ✅ `scrcpy-noconsole.vbs` - 无控制台模式启动
- ✅ `open_a_terminal_here.bat` - 打开终端

### 3.3 依赖库 (DLL)
- ✅ `SDL2.dll` - SDL2 图形库
- ✅ `avcodec-61.dll` - FFmpeg 编解码器
- ✅ `avformat-61.dll` - FFmpeg 格式处理
- ✅ `avutil-59.dll` - FFmpeg 工具库
- ✅ `swresample-5.dll` - FFmpeg 音频重采样
- ✅ `libusb-1.0.dll` - USB 通信库
- ✅ `AdbWinApi.dll` - ADB Windows API
- ✅ `AdbWinUsbApi.dll` - ADB USB API

### 3.4 其他文件
- ✅ `icon.png` - 应用图标
- ✅ `README.txt` - 使用说明
- ✅ `BUILD_INFO.txt` - 构建信息

---

## 4. 协议兼容性

### 4.1 TCP 视频流协议 (与 macOS 版本一致)
```
Header (16 bytes):
| magic(2) | type(1) | flags(1) | pts(8) | length(4) |

- magic: 0x5343 ("SC")
- type: 0x01=VIDEO_FRAME, 0x02=META
- flags: bit0=keyframe, bit1=config, bit2=discontinuity, bit3=eos
- pts: uint64 microseconds
- length: uint32 payload length
```

### 4.2 TCP 控制协议 (与 macOS 版本一致)
```
Keycode injection (14 bytes):
| type(1)=0 | action(1) | keycode(4) | repeat(4) | metastate(4) |

Touch event injection (32 bytes):
| type(1)=2 | action(1) | pointer_id(8) | x(4) | y(4) | 
| screen_width(2) | screen_height(2) | pressure(2) | 
| action_button(4) | buttons(4) |

Keyframe request (1 byte):
| type(1)=18 |
```

---

## 5. 与 Electron 集成

### 5.1 scrcpy.ts 服务调用方式
**文件:** `D:\PROJECT\studio_frontend\packages\main\src\services\real-phone\scrcpy.ts`

Windows 路径检测 (line 114-116):
```typescript
const candidates = isWindows
  ? ['scrcpy-launcher.cmd', 'scrcpy.exe']
  : ['scrcpy-launcher', 'scrcpy'];
```

启动参数 (line 202-224):
```typescript
const args: string[] = [
  '-s', deviceId,
  '--max-fps', `${maxFps}`,
  '--video-bit-rate', bitRate,
  '--window-title', windowTitle,
  '--no-audio',
  '--render-driver', 'opengl',
  `--scid=${scidHex}`,
  `--control-tcp=${controlPort}`,
  `--tcp-video=${tcpPort}`, '--no-window',
  '--max-size', `${maxSize}`,
  '--stay-awake',
  '--turn-screen-off',
];
```

### 5.2 与 macOS 版本对比
| 功能 | macOS | Windows | 状态 |
|------|-------|---------|------|
| TCP 视频流 | ✅ | ✅ | 兼容 |
| TCP 控制 | ✅ | ✅ | 兼容 |
| 会话 ID | ✅ | ✅ | 兼容 |
| 隐藏窗口 | ✅ | ✅ | 兼容 |
| 启动器脚本 | scrcpy-launcher (Node.js) | scrcpy-launcher.cmd | 等效 |

---

## 6. 结论

✅ **所有功能已就绪**

- 源代码包含所有必需的功能（TCP 视频流、TCP 控制、会话 ID）
- Windows 可执行文件已构建完成
- 所有依赖 DLL 已包含
- 启动器脚本已配置
- 文件已部署到目标目录

✅ **与 macOS 版本兼容**

- 使用相同的命令行参数
- 使用相同的 TCP 协议
- Electron 应用可以同时支持两个平台

✅ **可直接使用**

`D:\PROJECT\studio_frontend\assets\window\scrcpy` 目录已准备好供 Electron 应用使用。
