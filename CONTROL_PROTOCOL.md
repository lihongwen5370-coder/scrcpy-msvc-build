# scrcpy 控制通道协议（供 Electron 主进程对接）

本文档描述 scrcpy-server 的**控制通道**二进制协议（输入事件、剪贴板、应用启动、UHID 等），用于在 Electron 主进程自行构造控制消息发送到设备端。

数据来源（权威）：
- `app/src/control_msg.c` / `app/src/control_msg.h`
- `server/src/main/java/com/genymobile/scrcpy/control/ControlMessageReader.java`
- `server/src/main/java/com/genymobile/scrcpy/control/DeviceMessageWriter.java`
- `app/src/android/input.h` / `app/src/android/keycodes.h`

## 1. 连接与字节序

- 控制通道是 **scrcpy 客户端与 scrcpy-server 的控制 socket**，与 TCP 视频流**不是同一条通道**。
- 所有多字节整数均为 **大端序 (big-endian)**。
- 协议为**无总长度前缀**的流式协议：消息以 `type(1 byte)` 开头，长度由消息类型决定。

### 1.1 推荐方式（control-tcp）

当使用定制版 scrcpy 客户端（支持 `--control-tcp`）时，**推荐通过本地 TCP 端口接入控制**：

```
scrcpy --scid=1a2b3c4d --tcp-video=27183 --control-tcp=27184 --no-window
```

Electron 主进程连接 `127.0.0.1:27184` 发送控制协议即可。

说明：
- 该端口仅在 localhost 监听。
- 不需要 `adb forward`。
- 当前 `control-tcp` **不转发 UHID 类消息**（`UHID_CREATE/INPUT/DESTROY` 会被忽略）。

### 1.2 备用方式（ADB forward/reverse）

如果未启用 `--control-tcp`，控制 socket 仍是 `localabstract:scrcpy`；
指定 `--scid=<8hex>` 后为 `localabstract:scrcpy_<scid>`，可通过 adb 转发到本地端口。

#### 示例

单设备（默认 socket）：
```
adb -s <serial> forward tcp:41001 localabstract:scrcpy
```

多设备（固定 scid，避免冲突）：
```
scrcpy --scid=1a2b3c4d --tcp-video=27183
adb -s <serial> forward tcp:41002 localabstract:scrcpy_1a2b3c4d
```

Electron 主进程连接 `127.0.0.1:41002` 发送控制协议即可。

## 2. 基本约束

- 最大消息体大小：`256 KiB`（`1 << 18`）。
- `INJECT_TEXT` 最大 UTF-8 字符串长度：`300` 字节。
- `SET_CLIPBOARD` 最大 UTF-8 字符串长度：`256KiB - 14`。

## 3. 客户端 -> 设备（ControlMessage）

### 3.1 消息类型定义

| type | 含义 |
| --- | --- |
| 0 | INJECT_KEYCODE |
| 1 | INJECT_TEXT |
| 2 | INJECT_TOUCH_EVENT |
| 3 | INJECT_SCROLL_EVENT |
| 4 | BACK_OR_SCREEN_ON |
| 5 | EXPAND_NOTIFICATION_PANEL |
| 6 | EXPAND_SETTINGS_PANEL |
| 7 | COLLAPSE_PANELS |
| 8 | GET_CLIPBOARD |
| 9 | SET_CLIPBOARD |
| 10 | SET_DISPLAY_POWER |
| 11 | ROTATE_DEVICE |
| 12 | UHID_CREATE |
| 13 | UHID_INPUT |
| 14 | UHID_DESTROY |
| 15 | OPEN_HARD_KEYBOARD_SETTINGS |
| 16 | START_APP |
| 17 | RESET_VIDEO |

### 3.2 通用数据结构

#### 3.2.1 Position（触摸/滚动位置）

```
position = x(int32) + y(int32) + screenWidth(uint16) + screenHeight(uint16)
```

- `x`, `y`：像素坐标
- `screenWidth`, `screenHeight`：屏幕尺寸（用于坐标映射）

#### 3.2.2 字符串

- 标准字符串：`len(uint32) + utf8 bytes`
- 短字符串（tiny）：`len(uint8) + utf8 bytes`

### 3.3 消息编码细节

> 所有字段均为 big-endian。

#### 0) INJECT_KEYCODE
```
type(1)
action(1)
keycode(int32)
repeat(int32)
metastate(int32)
```
- `action` 取值见 `app/src/android/input.h` 的 `android_keyevent_action`
- `keycode` 见 `app/src/android/keycodes.h`
- `metastate` 见 `android_metastate`

#### 1) INJECT_TEXT
```
type(1)
text_len(uint32)
text(utf8)
```

#### 2) INJECT_TOUCH_EVENT
```
type(1)
action(1)
pointerId(uint64)
position(x,y,w,h)
pressure(uint16 fixed point)
actionButton(int32)
buttons(int32)
```
- `action` 见 `android_motionevent_action`
- `pressure`：u16 fixed-point，`0..1`（`sc_float_to_u16fp()`）
- `buttons` 见 `android_motionevent_buttons`

特殊 pointerId（uint64，二进制补码）：
- 鼠标：`0xFFFFFFFFFFFFFFFF`（-1）
- 手指：`0xFFFFFFFFFFFFFFFE`（-2）
- 虚拟指（捏合缩放）：`0xFFFFFFFFFFFFFFFD`（-3）

#### 3) INJECT_SCROLL_EVENT
```
type(1)
position(x,y,w,h)
hscroll(int16 fixed point)
vscroll(int16 fixed point)
buttons(int32)
```
- hscroll/vscroll 原始范围 `[-16, 16]`，序列化前会缩放到 `[-1,1]` 再转 i16 fixed-point。

#### 4) BACK_OR_SCREEN_ON
```
type(1)
action(1)
```
`action` 同 keyevent action。

#### 5) EXPAND_NOTIFICATION_PANEL
```
type(1)
```

#### 6) EXPAND_SETTINGS_PANEL
```
type(1)
```

#### 7) COLLAPSE_PANELS
```
type(1)
```

#### 8) GET_CLIPBOARD
```
type(1)
copyKey(1)
```
`copyKey`: 0=none, 1=copy, 2=cut。

#### 9) SET_CLIPBOARD
```
type(1)
sequence(uint64)
paste(1)
text_len(uint32)
text(utf8)
```

#### 10) SET_DISPLAY_POWER
```
type(1)
on(1) // 0 or 1
```

#### 11) ROTATE_DEVICE
```
type(1)
```

#### 12) UHID_CREATE
```
type(1)
id(uint16)
vendorId(uint16)
productId(uint16)
name_len(uint8)
name(utf8)
report_desc_size(uint16)
report_desc(bytes)
```

#### 13) UHID_INPUT
```
type(1)
id(uint16)
size(uint16)
data(bytes)
```

#### 14) UHID_DESTROY
```
type(1)
id(uint16)
```

#### 15) OPEN_HARD_KEYBOARD_SETTINGS
```
type(1)
```

#### 16) START_APP
```
type(1)
name_len(uint8)
name(utf8)
```

#### 17) RESET_VIDEO
```
type(1)
```

## 4. 设备 -> 客户端（DeviceMessage）

由 server 通过控制通道返回，编码方式同样为 big-endian。

### 4.1 消息类型

| type | 含义 |
| --- | --- |
| 0 | CLIPBOARD |
| 1 | ACK_CLIPBOARD |
| 2 | UHID_OUTPUT |

### 4.2 消息编码

#### 0) CLIPBOARD
```
type(1)
text_len(uint32)
text(utf8)
```

#### 1) ACK_CLIPBOARD
```
type(1)
sequence(uint64)
```

#### 2) UHID_OUTPUT
```
type(1)
id(uint16)
size(uint16)
data(bytes)
```

## 5. Electron 主进程对接建议

- 建议直接参考 `app/src/control_msg.c` 的序列化逻辑，保证字段和长度完全一致。
- 控制通道是**流式协议**，发送时按顺序写入即可；接收端按 `type` 解析。
- 需要使用 `screenWidth/screenHeight` 做坐标映射，否则触控偏移明显。
- 由于没有总长度字段，**必须严格按 type 解析**。
 - 当使用 `--control-tcp` 时，**不要再用 adb forward 连接 localabstract**，避免与内部控制通道冲突。

## 6. 关联文件定位

- 控制消息序列化（客户端侧）：`app/src/control_msg.c`
- 控制消息定义：`app/src/control_msg.h`
- 服务端解析：`server/src/main/java/com/genymobile/scrcpy/control/ControlMessageReader.java`
- 服务端回包：`server/src/main/java/com/genymobile/scrcpy/control/DeviceMessageWriter.java`
- Android 输入常量：`app/src/android/input.h`、`app/src/android/keycodes.h`
