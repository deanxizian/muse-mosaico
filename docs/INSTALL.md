# 安装与构建

适用设备为 16 MB Flash、480 × 480 屏幕的 ESP-Mosaico 主机，芯片 ESP32-S31。0.1.11 使用 `esp-mosaico/v2` 接口，要求 Recovery ABI 2 和 Vibe Mode 0.2.0 或以上兼容版本。实机验证所用 Vibe Mode 版本为 0.5.1。

请先备份需要保留的应用与设置。完整更新包包含分区表和应用。安装会替换当前应用，布局变化可能使原有数据不可用。尚未初始化 Vibe 或版本不兼容的设备，请先查看[乐鑫设备模式文档](https://github.com/esp-mosaico/esp-mosaico-vibe/blob/f607b0bade5ec08e9ee256e8febe185ef41bd388/docs/device-modes_CN.md)。不要用整片擦除、裸写 BIN 或通用的 `idf.py flash` 安装这份固件。

## 用发布包装机

1. 下载仓库 [Releases](https://github.com/deanxizian/muse-mosaico/releases/tag/v0.1.11) 中同一版本的 `.irisfw` 和 `.sha256` 文件，放在同一目录。当前发布包未签名，校验值可用于核对文件完整性。
2. 在下载目录执行下列命令，确认输出为 `OK`。

```sh
shasum -a 256 -c Muse-Mosaico-0.1.11-vibe2.irisfw.sha256
```

3. 按[乐鑫 Vibe 工作区说明](https://github.com/esp-mosaico/esp-mosaico-vibe/blob/f607b0bade5ec08e9ee256e8febe185ef41bd388/README_CN.md)准备环境。下面示例使用工作区中的 `projects/my_app` 作为 Gateway 项目。若你已有其他 Gateway 项目，请替换项目路径。使用数据线连接目标设备并运行枚举命令。

```sh
python3 mosaico.py iris list --project projects/my_app
```

4. 核对目标设备、恢复版本、分区布局及备份。把下面的示例路径和设备 ID 换成自己的值。在 Vibe 工作区运行[系统更新](https://github.com/esp-mosaico/esp-mosaico-vibe/blob/f607b0bade5ec08e9ee256e8febe185ef41bd388/docs/mosaico-cli_CN.md)，写入期间保持连接和供电。

```sh
python3 mosaico.py iris system-update --project projects/my_app \
  --device-id "YOUR_DEVICE_ID" \
  --bundle "/path/to/Muse-Mosaico-0.1.11-vibe2.irisfw"
```

5. 看到主机首页后，按[配对说明](USAGE.md)导入自己的 SDK Token。已有有效配对的主机可直接检查连接状态。

开发时若已从源码构建，而且确认设备的分区表和资源完全一致，可按 Vibe 文档选择 `iris app-update` 只更新应用。本次实机升级采用此方式。遇到分区校验失败应先核实布局。

## 从源码构建

以下脚本面向 macOS，依赖 Git、Python 3.12 和 Xcode Command Line Tools。请在仓库根目录执行。第一次运行需联网下载工具、SDK、子模块和组件。在本地准备好依赖后，可以复用 `.local/`。

```sh
./scripts/bootstrap.sh
./scripts/build.sh
./scripts/sdk-tests.sh
./scripts/usb-test.sh
```

`build.sh` 依次校验锁定版本、编译应用、运行主机端界面测试和旁聊测试，并打包检查更新文件。构建和测试命令不会刷写设备。输出为 `build/Muse-Mosaico-<版本号>-vibe2.irisfw` 和校验文件，版本号取自 [version.txt](../version.txt)。模拟截图在 `build/preview/`，日志在 `.local/logs/`。

| 依赖 | 固定版本 |
| --- | --- |
| Muse Gadget SDK | [61fa0f1](https://github.com/meta/muse-gadget-sdk/tree/61fa0f101b6900e0d3a1df28435092bfd781a34c) |
| ESP-IDF | [7b9cc1a](https://github.com/espressif/esp-idf/tree/7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe) |
| 编译用 Vibe 工作区 | [1872fd8](https://github.com/esp-mosaico/esp-mosaico-vibe/tree/1872fd88c01d7807556d01fd2a19864e40a307c9) |
| 编译用 Mosaico Utils | [be151ae](https://github.com/esp-mosaico/esp-mosaico-utils/tree/be151ae047014e79a9c7ae0092dd203844499003) |
| ESP-IDF 组件 | [dependencies.lock](../dependencies.lock) |

## 可选的 Mac USB 工具

主机可以直接录入令牌和代理。要用仓库内的两个 `.command` 工具，请在完成上面的依赖准备之后，另行配置专用于设备连接的 [Vibe 工作区](https://github.com/esp-mosaico/esp-mosaico-vibe/tree/f607b0bade5ec08e9ee256e8febe185ef41bd388)。它与编译用版本分开维护。以下首次准备命令在仓库根目录执行。

```sh
git clone --no-checkout https://github.com/esp-mosaico/esp-mosaico-vibe.git .local/esp-mosaico-vibe-update
git -C .local/esp-mosaico-vibe-update checkout --detach f607b0bade5ec08e9ee256e8febe185ef41bd388
git -C .local/esp-mosaico-vibe-update submodule update --init -- submodule/esp-mosaico-utils
```

通过上面的 `iris list` 找到 USB 设备 ID。将确认过的 32 位小写十六进制 ID 单独保存到本机 `.local/usb-device-id`，只写一行。这里使用设备 ID，SDK Token 只在安全输入框中填写。不要公开这个文件。工具会为该设备临时建立工程链接。操作步骤详见[令牌和代理设置](USAGE.md)。
