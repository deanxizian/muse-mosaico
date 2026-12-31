# Muse for ESP-Mosaico

让 ESP-Mosaico 主机直接通过 Wi-Fi 和 Muse 对话。点一次「语音通话」就能连续聊天，也可以按住留言、松开发送，在屏幕上看文字回复。两种方式共用主机专属旁聊。

这是一个基于 [Meta Muse Gadget SDK](https://github.com/meta/muse-gadget-sdk) 的非官方项目，只用主机自带的屏幕、麦克风、扬声器和按键。

**[下载 0.1.11](https://github.com/deanxizian/muse-mosaico/releases/tag/v0.1.11)** · [安装与构建](docs/INSTALL.md) · [配对与日常使用](docs/USAGE.md) · [验证记录](docs/VERIFICATION.md)

| 首页 | 语音通话 | 留言回复 |
| :---: | :---: | :---: |
| ![待机首页](docs/images/home.png) | ![通话计时与麦克风指示](docs/images/call.png) | ![收到文字回复](docs/images/reply.png) |

预览由项目的 LVGL 测试程序生成，使用设备字库、SDK 内置形象和示例文字。

## 开始使用

1. **确认机型。** 适配 ESP-Mosaico 主机，ESP32-S31、16 MB Flash、480 × 480 触屏。要求 Vibe Mode 的 `esp-mosaico/v2` 接口、Recovery ABI 2、兼容版本 0.2.0 或以上。实机测试使用 0.5.1。
2. **安装固件。** 下载[完整更新包](https://github.com/deanxizian/muse-mosaico/releases/download/v0.1.11/Muse-Mosaico-0.1.11-vibe2.irisfw)和 [SHA-256 校验文件](https://github.com/deanxizian/muse-mosaico/releases/download/v0.1.11/Muse-Mosaico-0.1.11-vibe2.irisfw.sha256)。完整包会写分区表和主应用，请先备份，按[安装说明](docs/INSTALL.md)核对兼容性。此包未签名。
3. **绑定自己的 Muse。** 阅读 [Muse SDK Token 条款](https://gadgets.muse.ai/sdk-terms)，在 [Muse Gadgets](https://gadgets.muse.ai/settings/sdk-tokens) 申请自己的令牌。可在主机录入，也可通过 Mac 和 USB 导入。固件不含个人令牌。
4. **连接网络。** 首次绑定需要手机 Muse 和蓝牙。之后日常对话由主机通过 Wi-Fi 连接 Muse。需要代理的网络可单独设置 SOCKS5，使用电脑代理时要保持电脑和代理在线。

## 两种对话方式

| 操作 | 主机上的效果 |
| --- | --- |
| 点「语音通话」 | 接通后直接说话，听完 Muse 的回答再接着说。点「结束通话」挂断。 |
| [按住留言](docs/images/record.png) | 按住录音，松开发送。收到文字后可以立即发下一条，也可以点正文[展开阅读](docs/images/reader.png)。 |
| 按机身 AI 键 | 轻按拨号或挂断，长按留言。 |
| 点右上角[设置](docs/images/settings.png) | 调节亮度、音量和息屏时间，管理网络、蓝牙和账号。开机亮度 40%，音量 90%。 |

主机使用独立旁聊。首次通话或留言时建立云端会话，旁聊不可用时不会自动转发到主聊天。账号级记忆仍由 Muse 管理。

实时通话采用轮流说话的方式，播放回答时暂停采集麦克风。普通留言使用语音输入和文字回复。主机联网后会把语音发送到 Muse 处理，最近一条可展开的文字回复保存在内存中。请勿将令牌、个人配置和原始设备日志贴到公开 Issue。

## 开发与来源

- [界面](src/panel.c)和[交互状态](src/session.c)控制首页、设置、通话和长文本阅读。
- [硬件接入](src/port.c)处理按键、时钟、网络状态与语音会话。[旁聊适配](scripts/side_chat.py)为主机指定独立的会话目标。
- [构建脚本](scripts/build.sh)在 macOS 上编译、测试并打包。[SDK 适配脚本](scripts/adapter.py)在构建目录生成适配代码，保留上游工作区原样。
- 版本和依赖见[构建说明](docs/INSTALL.md)与 [dependencies.lock](dependencies.lock)。Muse SDK、ESP-IDF、ESP-Iris、LVGL、字库等上游组件保留各自的许可与署名，见[第三方声明](THIRD_PARTY_NOTICES.txt)。
