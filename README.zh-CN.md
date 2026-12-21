# KK — M5Stack StopWatch 表情角色

[English](README.md) | [简体中文](README.zh-CN.md)

[![构建固件](https://github.com/kkk477585-del/m5stack-stopwatch-avatar/actions/workflows/build.yml/badge.svg)](https://github.com/kkk477585-del/m5stack-stopwatch-avatar/actions/workflows/build.yml)
[![许可证：AGPL v3](https://img.shields.io/badge/License-AGPL_v3-blue.svg)](LICENSE)

认识一下 **KK**：一个住在 M5Stack StopWatch 里的小表情角色。

KK 运行在 M5Stack StopWatch 的圆形 AMOLED 屏幕上。它的眼睛、眼皮、眉线、关键帧和过渡均由 C++ 实时绘制，不使用图片序列帧。产品画面保持纯黑背景，并针对 466 × 466 圆屏、局部刷新和直接交互进行了优化。

本仓库是上游项目 [Trentct/m5stack-stopwatch-avatar](https://github.com/Trentct/m5stack-stopwatch-avatar) 的分支。原始 KK 角色、硬件接入、AGPL v3 许可证和第三方声明均来自该项目。本分支新增了 5 种自定义动画表情，以及可选的巴法云远程控制。

> 这是一个社区项目，与 M5Stack 官方没有隶属或背书关系。

## 主要特点

- 12 种原有程序化表情：`idle`、`listening`、`thinking`、`happy`、`excited`、`curious`、`confused`、`angry`、`surprised`、`sad`、`sleepy`、`dizzy`；
- 5 种自定义动画表情：`wink`、`squint`、`cozy`、`pout`、`sweat`，带弹簧形变进出场、持续表情动作，以及触摸/倾斜跟随；
- 以 60 fps 为目标渲染，使用动态脏矩形减少 AMOLED 传输开销；
- 支持单击、双击、长按、连续触摸跟随和上下/左右滑动；
- 加速度计与陀螺仪共同驱动倾斜跟随，眼睛先移动、头部稍后跟随；
- 连续 4 次强力左右往复摇动会触发循环的旋涡眩晕；
- A/B 实体键浏览表情，并由震动马达提供反馈；
- 长按 A+B 进入硬件诊断；
- 长按 B 约 3 秒打开 `StopWatch-WiFi` 配网门户；
- 可选通过巴法云 HTTP 轮询接收远程表情和震动命令；
- 串口语义命令为未来语音识别或外部控制提供稳定入口。

## 自定义动画表情

这 5 种自定义表情继续遵守产品视觉边界：纯黑背景，只使用白色或浅灰色程序化线条。进入和离开时用弹簧把上一张脸过渡到新形状；播放期间会持续运动，并像原来的眼睛一样跟随触摸或倾斜。线条绘制改为跨距填充的胶囊描边，不再使用逐像素的 `drawWideLine`。

| 表情 | 视觉行为 |
| --- | --- |
| `wink` | 左眼保持与原来 `idle` 相同的全宽眼睛；右眼闭合，并周期性再眨一次 |
| `squint` | `> <` 双眼有节奏地挤压、拉伸和弹跳 |
| `cozy` | 柔和的 `U U` 弧线轻轻漂浮、摇摆和呼吸 |
| `pout` | 双眼都清晰可见，呈委屈下垂，并缓慢加深再放松 |
| `sweat` | 平直双眼、循环滑落的汗滴，以及小小的 `^` 嘴 |

串口命令、A/B 浏览和远程消息都可以像原有目录一样使用这些名称。

## 交互方式

| 操作 | 结果 |
| --- | --- |
| 单击 | 从 `happy`、`wink`、`cozy`、`squint`、`curious` 等反应中变化选择 |
| 双击 | 从 `surprised`、`excited`、`squint`、`sweat`、`pout` 等反应中变化选择 |
| 按住并移动 | 眼睛和头部持续跟随触点 |
| 长按 | `angry` |
| 左右滑动 | 跟手预览并切换相邻表情 |
| 向上 / 向下滑动 | `surprised` / `sleepy` |
| 缓慢倾斜设备 | 视线持续跟随倾斜方向 |
| 中等力度碰撞或快速晃动 | 触发一次带震动的短暂变化反应 |
| 4 次强力左右往复摇动 | 循环 `dizzy`，设备停稳后恢复 |
| A / B | 上一个 / 下一个表情 |
| 长按 A+B | 进入 / 退出硬件诊断 |
| 长按 B 约 3 秒 | 打开或保持 `StopWatch-WiFi` 配网门户 |

`idle`、`listening` 和 `thinking` 是可持续停留的基础状态。其他反应播放完成后会返回触发前的基础状态，而不是固定回到待机。设备处于待机时，也可能在短暂等待后静默播放一次变化表情。

## 远程控制与 Wi-Fi 配网

远程控制是可选功能。即使没有 `src/remote_secrets.h`，固件也可以编译和运行。此时不会轮询巴法云；如果还没有保存 Wi-Fi，设备会打开 `StopWatch-WiFi` 配网门户，而不会去连接默认热点。

### 配置巴法云凭据

1. 复制示例头文件：

```sh
cp src/remote_secrets.example.h src/remote_secrets.h
```

2. 在 `src/remote_secrets.h` 中填入自己的值：

- `REMOTE_BEMFA_UID`：巴法云私钥 / UID
- `REMOTE_BEMFA_TOPIC`：接收远程消息的主题
- `REMOTE_DEFAULT_WIFI_SSID_1`：可选的默认 2.4 GHz 热点
- `REMOTE_DEFAULT_WIFI_SSID_2`：可选的备用默认 SSID
- `REMOTE_DEFAULT_WIFI_PASS`：上述默认热点的密码

3. 请把 `src/remote_secrets.h` 留在本地。该文件已加入 `.gitignore`，不要提交到仓库。

未使用的宏保持空字符串 `""` 即可。如果 `REMOTE_BEMFA_UID` 或 `REMOTE_BEMFA_TOPIC` 为空，固件会跳过巴法云轮询。如果 NVS 中没有已保存的 Wi-Fi，且 `REMOTE_DEFAULT_WIFI_SSID_1` 为空，固件会跳过默认热点并打开配网门户。

### 配网门户

长按 B 约 3 秒，或在 Wi-Fi 无法连接时等待设备自动打开门户。连接 `StopWatch-WiFi` 热点后访问 `http://192.168.4.1/`，选择 2.4 GHz 网络并保存。凭据会写入 NVS，保存成功后门户会关闭。

### 远程消息格式

巴法云消息格式为：

```text
<expression>|<seq>|<vibrate>
```

- `<expression>` 是任意目录中的表情名，例如 `happy`、`wink` 或 `idle`
- `<seq>` 是序号；出现新序号时视为一条新命令
- `<vibrate>` 可选：`1` 播放较强的双脉冲震动，`2` 播放更强的三脉冲震动

也可以只发送表情名。示例：`wink|12|1`。

## 硬件

- [M5Stack StopWatch Dev Kit（C152）](https://docs.m5stack.com/en/core/StopWatch)
- ESP32-S3R8、16 MB Flash、8 MB PSRAM
- 1.75 英寸 466 × 466 圆形 AMOLED 触摸屏
- BMI270 六轴惯性传感器
- CST820B 触摸控制器
- 两个可编程按键和内置震动马达

接口、地址和当前验证边界请参阅[硬件基础资料](docs/HARDWARE_BASELINE.md)。

## 编译

需要准备：

- [PlatformIO Core](https://platformio.org/) 6.1.18
- USB-C 数据线
- M5Stack StopWatch

已经验证的依赖提交均锁定在 [`platformio.ini`](platformio.ini) 中。

```sh
pio run
```

## 烧录与串口监视

通过 USB-C 连接 StopWatch。如果没有自动开始烧录，可以按住复位键约两秒，在绿色 LED 亮起时松开。

```sh
pio run --target upload
pio device monitor --baud 115200
```

串口监视器接受 `happy`、`thinking`、`dizzy`、`wink`、`sweat` 等表情名称，也支持以下播放测试命令：

```text
once <expression>
loop <expression>
pingpong <expression>
```

## 仓库结构

| 路径 | 用途 |
| --- | --- |
| `src/avatar_engine.*` | 表情目录、时间轴、缓动、绘制和交互物理 |
| `src/main.cpp` | 设备初始化、触摸、IMU、按键、震动、诊断、串口和远程命令 |
| `src/remote_control.*` | 非阻塞 Wi-Fi 配网门户和巴法云 HTTP 轮询 |
| `src/remote_secrets.example.h` | 巴法云 / 默认 Wi-Fi 占位宏；复制为 `src/remote_secrets.h` 后填写 |
| `docs/HARDWARE_BASELINE.md` | 硬件能力和验证边界 |
| `docs/ENGINEERING_NOTES.md` | 渲染实验、测量数据和实现决策 |
| `docs/ROADMAP.md` | 计划工作和暂不支持的能力 |

## 当前限制

- 麦克风和离线语音识别尚未接入，串口命令只是模拟语义语音事件。
- 音频播放、RTC、深度睡眠、唤醒策略和外部扩展口尚未集成。
- 尚未针对长期常亮使用优化续航；开启 Wi-Fi 并持续轮询会增加功耗。
- 动作与手势的主观体验可能会随设备握持方式而变化。
- 自定义表情、远程控制、配网门户和更强的远程震动模式，在本次源码发布后仍需在真实 StopWatch 上观察确认。

## 灵感与来源

本分支基于 [Trentct/m5stack-stopwatch-avatar](https://github.com/Trentct/m5stack-stopwatch-avatar)。再分发时请完整保留上游版权、[LICENSE](LICENSE)（GNU AGPL v3 或更高版本）和 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

原项目的表情、动画和播放分层受到 [Bible Strong Avatar Lab](https://github.com/smontlouis/bible-strong-avatar-lab) 启发。它是针对 ESP32 硬件重新实现的独立 C++ 项目，不包含上游网页应用、TypeScript 源码、导出的角色数据或视觉素材。

两者的关系可以概括为：**受到架构启发，为完全不同的硬件重新实现。**

硬件初始化、引脚映射和 IMU 屏幕坐标处理参考了 M5Stack 官方的 [StopWatch User Demo](https://github.com/m5stack/M5StopWatch-UserDemo)。详情请参阅[第三方声明](THIRD_PARTY_NOTICES.md)。

## 参与贡献

欢迎提交 Issue 和 Pull Request。修改前请阅读 [CONTRIBUTING.md](CONTRIBUTING.md)，并运行 `pio run`。涉及硬件的结论应尽可能附上真机验证证据。

## 许可证

本项目使用 [GNU Affero General Public License v3.0 or later](LICENSE) 开源。
