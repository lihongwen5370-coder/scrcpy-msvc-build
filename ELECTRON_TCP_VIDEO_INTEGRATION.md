# scrcpy TCP 视频流接入文档（Electron/Node.js）

本文档面向 Electron/Node.js 开发：说明如何从定制版 scrcpy 获取视频流并按 TCP 协议稳定解析，适用于前端播放器（WebCodecs/自研解码）对接。

## 快速开始

### 1) 编译（macOS 示例）

仅编译客户端即可（避免 Java 依赖）：

```bash
cd /Users/leon/product/scrcpy
meson setup --wipe build -Dcompile_server=false --buildtype=release
meson compile -C build
```

可执行文件：
- `build/app/scrcpy`

### 2) 启动 scrcpy（开启 TCP 视频输出）

```bash
./build/app/scrcpy --tcp-video=27183
```

行为说明：
- 监听 `127.0.0.1:27183`
- 启用 `--tcp-video` 后默认 `--no-window`
- 支持多个客户端同时连接
- 新客户端会等待 keyframe 后开始下发视频帧
- 服务端会主动请求关键帧，并在必要时基于 NAL 解析兜底标记 keyframe
- **输出格式固定为 Annex-B**，并在 META 中标记 `format=annexb`
- 服务端会稳定发送 CONFIG（SPS/PPS），并可在关键帧前重复发送作为双保险
- 慢客户端不会阻塞主流程：写失败或阻塞将被断开

### 2.1 同时启用控制通道（推荐）

使用定制版 scrcpy 客户端时，可同时暴露控制通道到本地 TCP：

```bash
./build/app/scrcpy --scid=1a2b3c4d --tcp-video=27183 --control-tcp=27184 --no-window
```

Electron 主进程：
- 视频：连接 `127.0.0.1:27183`
- 控制：连接 `127.0.0.1:27184` 并发送控制协议（见 `CONTROL_PROTOCOL.md`）

注意：
- `--control-tcp` 仅监听 localhost。
- 使用 `--control-tcp` 时 **不需要 adb forward**。

### 3) 协议验证（最小 client）

```bash
python3 tools/tcp_video_client.py 127.0.0.1 27183
```

输出将打印 META 与每帧的 flags/PTS/长度。

## TCP 分帧协议（必须严格遵守）

所有整数均为 **大端序 (big-endian)**。

```
| magic(2) | type(1) | flags(1) | pts(8) | length(4) | payload(length) |
```

### 字段定义

- `magic`：固定 `0x53 0x43`（ASCII `"SC"`），用于 resync
- `type`：
  - `0x01` = `VIDEO_FRAME`
  - `0x02` = `META`（payload 为 UTF-8 JSON）
- `flags`：
  - bit0：`keyframe`
  - bit1：`config`（SPS/PPS 等配置包）
  - bit2：`discontinuity`（编码会话变化/新客户端起播等）
  - bit3：`eos`（结束，`length=0`）
- `pts`：`uint64`，单位 **microseconds**
- `length`：`uint32`，payload 长度
- `payload`：
  - `VIDEO_FRAME`：编码后的 access unit（固定 Annex-B）
  - `META`：UTF-8 JSON（见下）

### META (type=0x02) payload 结构

示例：

```json
{"version":1,"codec":"h264","format":"annexb","width":1920,"height":1080,"scrcpy":"3.3.4"}
```

字段可能扩展：接收端应允许出现未知字段并忽略。

## Electron/Node.js 接收与解析示例

以下示例演示 TCP 连接与拆包（必须处理粘包/拆包）：

```js
import net from "net";

const HOST = "127.0.0.1";
const PORT = 27183;

const MAGIC0 = 0x53; // 'S'
const MAGIC1 = 0x43; // 'C'
const HEADER_SIZE = 16;

const TYPE_VIDEO_FRAME = 0x01;
const TYPE_META = 0x02;

function flagsToStr(flags) {
  const parts = [];
  if (flags & 0x01) parts.push("keyframe");
  if (flags & 0x02) parts.push("config");
  if (flags & 0x04) parts.push("discontinuity");
  if (flags & 0x08) parts.push("eos");
  return parts.length ? parts.join("|") : "-";
}

let buf = Buffer.alloc(0);

function tryParse() {
  while (buf.length >= 2) {
    // resync
    let i = 0;
    while (i + 1 < buf.length && !(buf[i] === MAGIC0 && buf[i + 1] === MAGIC1)) {
      i++;
    }
    if (i > 0) buf = buf.slice(i);
    if (buf.length < HEADER_SIZE) return;

    const type = buf.readUInt8(2);
    const flags = buf.readUInt8(3);
    const pts = buf.readBigUInt64BE(4); // BigInt
    const length = buf.readUInt32BE(12);

    if (buf.length < HEADER_SIZE + length) return;
    const payload = buf.slice(HEADER_SIZE, HEADER_SIZE + length);
    buf = buf.slice(HEADER_SIZE + length);

    if (type === TYPE_META) {
      console.log("META", payload.toString("utf8"));
      continue;
    }

    if (type === TYPE_VIDEO_FRAME) {
      console.log("VIDEO_FRAME", flagsToStr(flags), "pts(us)=", pts.toString(), "len=", length);
      if (flags & 0x08) {
        console.log("EOS");
        return;
      }
      // payload 是完整的 access unit，按你的解码方案处理即可
      continue;
    }

    console.warn("UNKNOWN type=", type, "flags=", flags);
  }
}

const sock = net.createConnection({ host: HOST, port: PORT }, () => {
  sock.setNoDelay(true);
  console.log(`connected ${HOST}:${PORT}`);
});

sock.on("data", (chunk) => {
  buf = Buffer.concat([buf, chunk]);
  tryParse();
});

sock.on("close", () => console.log("socket closed"));
sock.on("error", (e) => console.error("socket error", e));
```

## 运行时语义（对接方必须理解）

- **帧边界**：由 `length` 保证，不需要扫描起始码来切帧。
- **新客户端起播**：服务端按顺序发送：
  1) `META(type=0x02)`
  2) `VIDEO_FRAME(flags=config|discontinuity)`（如已有缓存 config）
  3) `VIDEO_FRAME(flags=keyframe)`（关键帧）
- **关键帧双保险**：服务端可在关键帧前重复发送 CONFIG（SPS/PPS）
- **discontinuity**：表示“与之前不连续”，常见原因：
  - 新客户端首次接收
  - 编码重置（旋转、分辨率变化、重连）
- **慢客户端处理**：读取/处理跟不上会被断开；应解耦 IO 与解码并允许丢帧。

## 控制通道对接要点

- 控制协议见 `CONTROL_PROTOCOL.md`。
- 控制端口建议使用 `--control-tcp` 暴露本地端口，避免与 scrcpy 内部控制通道冲突。
- 不要把控制消息发到 `--tcp-video` 端口。

## 常见问题与排查

### 1) 一直等 keyframe？
- 确认设备端编码器是否工作正常，可保持屏幕持续变化。
- 在 scrcpy 日志中查找 `tcp-video` 的 `keyframe` 相关日志。
- 可尝试更换编码器：`--video-encoder=xxx`。
- 客户端可通过控制通道请求关键帧（见下）

### 2) META/CONFIG 没收到？
- 服务端在连接后会尽快发送 META/CONFIG，但仍可能受编码器初始化影响。
- 只要连接建立，等待即可，必要时重连。

### 3) 解码失败或花屏？
- 确认 CONFIG（SPS/PPS）已被应用到解码器。
- 注意 Annex-B/AVCC 差异：有些解码器需要长度前缀（AVCC）。

### 4) 控制无效？
- 若未启用 `--control-tcp`，控制通道必须通过 `adb forward localabstract:scrcpy[_<scid>]`。
- 若启用了 `--control-tcp`，请确认 Electron 连接的是 control 端口而非视频端口。

## 客户端请求关键帧（推荐）

当 decoder 等待关键帧超时（例如 1~2s）时，建议通过控制通道请求关键帧，而不是直接重连推流：

```js
// Control TCP: 发送 TYPE_REQUEST_KEYFRAME (0x12)
const TYPE_REQUEST_KEYFRAME = 0x12; // 18
socket.write(Buffer.from([TYPE_REQUEST_KEYFRAME]));
```

说明：
- 该消息是控制通道“空负载”消息，仅 1 字节类型字段
- 服务端收到后会触发一次关键帧请求
- 如果连续多次无响应，再考虑重连推流

