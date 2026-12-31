"""Check this app's target, assembled image, and the two allowed update components."""
from pathlib import Path
import hashlib
import json
import re
import struct
import sys

b = Path("build")
cfg = dict(line.split("=", 1) for line in (b/"sdkconfig").read_text().splitlines() if line.startswith("CONFIG_"))
def check(ok, reason):
    if not ok:
        raise SystemExit(reason)

for item in ("MUSE_BOARD_ESP_MOSAICO", "MUSE_REALTIME_VOICE", "MUSE_CJK_FONT_NOTO",
             "LV_USE_FONT_COMPRESSED", "MUSE_VOICE_SESSION", "ESP_IRIS_TRANSPORT_USB",
             "SPIRAM_SPEED_200M", "ESPTOOLPY_FLASHSIZE_16MB"):
    check(cfg.get("CONFIG_" + item) == "y", f"Required setting missing: {item}")
for item in ("MUSE_MOSAICO_CAMERA", "HOMEHUB_TUNNEL", "MUSE_WAKEWORD_ENABLE", "MUSE_GADGET_BLE_AUDIO",
             "HOMEHUB_OTA_ENABLED", "ESP_IRIS_TRANSPORT_TCP", "ESP_IRIS_TRANSPORT_UART", "MUSE_MIRROR_IRIS",
             "GADGET_SDK_TOKEN_CONSOLE"):
    check(cfg.get("CONFIG_" + item) != "y", f"Unexpected feature: {item}")
check(cfg.get("CONFIG_GADGET_SDK_TOKEN") == '""', "The distributable must have an empty SDK token")
check(cfg.get("CONFIG_ESP_IRIS_PRODUCT_CONTRACT") == '"esp-mosaico/v2"', "Wrong Vibe product contract")
check(cfg.get("CONFIG_ESP_IRIS_RECOVERY_ABI") == "2", "Wrong recovery ABI")
check(cfg.get("CONFIG_IDF_TARGET") == '"esp32s31"', "Wrong chip")

parts = {}
data = (b/"partition_table/partition-table.bin").read_bytes()
for offset in range(0, len(data), 32):
    magic, t, st, address, size, label, flags = struct.unpack_from("<HBBII16sI", data, offset)
    if magic != 0x50AA:
        break
    parts[label.rstrip(b"\0").decode()] = (t, st, address, size)
check(parts.get("vibe_mode") == (0, 0x20, 0x20000, 0x1c0000), "Missing retained Vibe 0.2 slot")
check(parts.get("nvs") == (1, 2, 0x200000, 0x10000), "Unexpected NVS layout")
check(parts.get("main_app") == (0, 0x10, 0x210000, 0x600000), "Unexpected application slot")
image = (b/"muse-mosaico.bin").read_bytes()
check(image[0] == 0xe9 and int.from_bytes(image[12:14], "little") == 0x20, "Unexpected image target")
check(len(image) <= parts["main_app"][3], "Application exceeds main_app capacity")
check(not re.search(rb"mgst_[a-zA-Z0-9_-]{43}", image), "Unexpected SDK token in image")
check("按住留言".encode() in image and "更多设置".encode() not in image and "也可以使用机身".encode() not in image and "输入 SDK 令牌".encode() in image, "Missing Mosaico UI")
check("正在回复".encode() not in image and "正在结束".encode() not in image,
      "Intermediate reply or hang-up label still present")
check("正在聆听".encode() not in image and "正在拨号".encode() in image,
      "Call timer must replace the static listening label")
check(image[48:80].split(b"\0", 1)[0] == Path("version.txt").read_bytes().strip(), "Stale app version")
check(image[80:112].split(b"\0", 1)[0] == b"muse-mosaico", "Wrong application")
check("确认保存".encode() in image and b"Muse-Mosaico SDK USB v1" in image, "USB setup missing")
check("为当前 Wi-Fi 设置代理".encode() in image and cfg.get("CONFIG_ESP_HTTP_CLIENT_ENABLE_CUSTOM_TRANSPORT") == "y",
      "USB proxy setup or SDK transport missing")
commands = json.loads((b/"compile_commands.json").read_text())
for name in ("muse_chat_session.cpp", "muse_voice_call.cpp", "vm_api.c", "muse_input.c", "muse_mic_ring.c", "muse_ui.c", "muse_settings_ui.c", "muse_settings.c", "boards/board_esp_mosaico.c"):
    matches = [Path(entry["file"]).resolve() for entry in commands if entry["file"].endswith("/"+name)]
    check(matches == [(b/"adapter"/name).resolve()], f"Missing or duplicate adapter for {name}")
ui = (b/"adapter"/"muse_settings_ui.c").read_text()
for start, end, labels in [
    ("build_wifi_page", "tick_wifi", ["Wi-Fi", "扫描网络", "其他网络"]),
    ("build_ble_page", "tick_ble", ["蓝牙配对", "手机配对", "重置配对与 Wi-Fi"]),
    ("build_muse_page", "tick_muse", ["Muse 账号", "测试连接", "SDK 令牌", "服务器", "实例 ID"]),
    ("on_wifi_proxy", "tick_proxy", ["网络与代理", "代理方式", "服务器", "端口", "用户名", "密码", "保存", "忽略此网络"]),
]:
    section = ui.split(f"static void {start}(", 1)[1].split(f"static void {end}(", 1)[0]
    check("page(" in section and all(x in section for x in labels), f"Incomplete form {start}")
    check(section.index(labels[0]) < section.index(labels[-1]), f"Out-of-order controls in {start}")
check("mo_header(p, title, NULL)" in ui and 'mo_header(s_text, "", &s_text_title)' in ui and
      "on_gesture(" not in ui, "Settings navigation mismatch")
check("lv_obj_set_hidden(list, true);" in ui and "mo_settings_home()" in (b/"adapter/muse_ui.c").read_text(),
      "Settings root must switch as one page")
face = (b/"adapter/muse_ui.c").read_text()
unbind = "mo_unbind_volume_swipes(s_face, s_canvas, on_volume_swipe);"
check(face.count(", on_volume_swipe,") == 2 and face.count(unbind) == 1 and
      face.index("    build_screen();") < face.index(unbind) < face.index("    mo_device_mount("),
      "Unexpected volume swipe registration or mount order")
check(b"voice target: side confirmed" in image and b"voice target: side note" in image, "Missing side chat")
for text in ("专属旁聊", "留言已发送，等待回复", "网络与代理", "蓝牙配对", "代理方式", "测试连接", "语音通话", "结束通话", "松开发送", "等待回复", "按住留言"):
    check(text.encode() in image, f"Missing localized control {text}")
for name in ("muse_chat_session.cpp", "muse_review.c", "muse_chat_text.c", "muse_app.c"):
    matches = [entry for entry in commands if Path(entry["file"]).name == name]
    check(len(matches)==1 and "-DCONFIG_MUSE_LATEST_REPLY=1" in matches[0]["command"], f"Missing reply capture in {name}")
print(f"esp32s31 / main_app: {len(image):,} bytes, {parts['main_app'][3]-len(image):,} free. Profile OK.")

if sys.argv[1:]:
    check(len(sys.argv) == 3 and sys.argv[1] == "--inspection", "Expected --inspection FILENAME")
    inspected = json.loads(Path(sys.argv[2]).read_text())
    check(inspected["schema"] == "esp-iris-system-update/0.2", "Unexpected update schema")
    check(inspected["minimum_recovery_version"] == "0.2.0", "Wrong minimum Vibe version")
    check(inspected["chip_id"] == 0x20 and inspected["flash_size"] == 16*1024*1024, "Unexpected hardware profile")
    check(inspected["release"] == Path("version.txt").read_text().strip(), "Version mismatch")
    # ESP-Iris serializes the complete 4 KiB sector; IDF emits a 3 KiB table.
    check(0 < len(data) <= 4096, "Partition table too large")
    sector = data.ljust(4096, b"\xff")
    check(inspected["target_layout_sha256"] == hashlib.sha256(sector).hexdigest(), "Wrong partition layout")
    expected = [("partition_table", 0x8000, sector), ("application", 0x210000, image)]
    check(len(inspected["components"]) == len(expected), "Unexpected number of components")
    for component, (kind, address, source) in zip(inspected["components"], expected):
        check((component["kind"], component["target_offset"]) == (kind, address), "Unexpected write target")
        check(component["size"] == len(source), f"Wrong {kind} size")
        check(component["sha256"] == hashlib.sha256(source).hexdigest(), f"Wrong {kind} digest")
    print("Inspected partition table and main_app offsets, lengths and SHA-256 OK.")
