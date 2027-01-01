"""Local transfer controller. The credential lives in the secure Mac helper only.
The gateway receives the helper's sealed packet. No RPC performs a confirmation.
"""
import base64
import ipaddress
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
VIBE = ROOT / ".local/esp-mosaico-vibe-update"
PROJECT = Path("projects/muse_mosaico")
HELPER = ROOT / ".local/bin/muse-token"
SERVICE = "19795"
APP_VERSIONS = ("0.1.1", "0.1.2", "0.1.3", "0.1.4", "0.1.5",
                "0.1.6", "0.1.7", "0.1.8", "0.1.9", "0.1.10", "0.1.11", "0.1.12")
PROXY_VERSIONS = APP_VERSIONS[1:]  # The first release only imports the token.
STATUS, BEGIN, SUBMIT, CANCEL = (1, 2, 3, 4)
(IDLE, STARTING, READY, CHECKING, PROMPT, APPROVED, CANCELLED,
 EXPIRED, FAILED, LOCKED, INVALID, SAME, SAVED) = range(13)
MESSAGES = {LOCKED: "主机当前不允许导入。请回到未配对的首页。",
            FAILED: "主机没有完成验证或保存。", EXPIRED: "导入已超时。",
            CANCELLED: "导入已取消。", INVALID: "令牌格式不符合 SDK 要求。",
            SAME: "令牌指纹与主机一致，无需重复保存。"}

class Stop(Exception):
    pass

class Disconnected(Exception):
    pass

def iris(*args):
    try:
        res = subprocess.run([sys.executable, "mosaico.py", "iris", *args,
                              "--device-id", device_id, "--project", str(PROJECT), "--json"],
                             cwd=VIBE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                             timeout=12, check=True)
        data = json.loads(res.stdout)
    except (subprocess.SubprocessError, ValueError) as e:
        raise Disconnected() from e
    if not data.get("ok") or data.get("device_id") != device_id:
        raise Disconnected()
    return data

def boot():
    d = iris("device-status")["device"]
    if d.get("stale") or not d.get("present") or d["device_id"] != device_id:
        raise Disconnected()
    if (d["firmware_mode"] != "normal" or d["board_id"] != "esp-mosaico" or
            d["project_name"] != "muse-mosaico" or d["app_version"] not in APP_VERSIONS or
            d["transport"] != 1 or d["crash_count"] or d["busy_reasons"]):
        raise Stop("主机状态、USB 连接或固件版本不符合导入条件。")
    return d["boot_id"], d["firmware_sha256"]

def rpc(method=STATUS, packet=None):
    args = ["rpc", SERVICE, str(method)]
    if method == SUBMIT:
        if not packet or not re.fullmatch("[0-9a-f]{216}", packet):
            raise Stop("本地传输包无效。")
        args.extend(["--payload-hex", packet])
    body = base64.b64decode(iris(*args)["response"]["payload_base64"], validate=True)
    if len(body) != {READY: 41, PROMPT: 17}.get(body[0], 9) or body[0] > SAVED:
        raise Stop("主机返回的格式不匹配。")
    return body[0], body[1:9].decode("ascii"), body[9:]

def start():
    phase, current, key = rpc(BEGIN)
    limit = time.monotonic() + 15
    while phase == STARTING and time.monotonic() < limit:
        time.sleep(0.25)
        phase, current, key = rpc()
    if phase != READY:
        raise Stop(MESSAGES.get(phase, "主机未能开启导入窗口。"))
    return current, key

def probe():
    before = boot()
    old, key = start()
    # Encrypted, deliberately invalid dummy bytes. Must never enter the save UI.
    dummy = subprocess.check_output([HELPER, "--probe"], input=key.hex()+"\n",
                                    text=True, timeout=8).strip()
    phase, current, _ = rpc(SUBMIT, dummy)
    for _ in range(8):
        if phase != CHECKING:
            break
        phase, current, _ = rpc()
    if phase != INVALID or old != current:
        if phase == PROMPT:
            rpc(CANCEL)
        raise Stop("设备传输测试失败，阶段 %d。" % phase)
    _, other = start()
    if other == key or rpc(CANCEL)[0] != CANCELLED or boot() != before or rpc()[1] != old:
        raise Stop("取消测试未通过。")
    print("实机已解密并拒绝无效样本，取消测试通过，启动标识和原指纹未变。", flush=True)

def write_line(proc, value):
    proc.stdin.write(value+"\n")
    proc.stdin.flush()

def transfer():
    before = boot()
    phase, original, _ = rpc()
    if phase == LOCKED:
        raise Stop(MESSAGES[LOCKED])
    if phase in (STARTING, READY, CHECKING, PROMPT, APPROVED, SAVED):
        raise Stop("已有导入任务，请在主机上完成或取消。")
    with subprocess.Popen([HELPER], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, text=True) as gui:
        write_line(gui, device_id[-6:].upper())
        print("Mac 安全输入框已打开。", flush=True)
        if gui.stdout.readline().strip() != "ready":
            raise Stop(MESSAGES[CANCELLED])
        if boot() != before:
            raise Stop("主机已重启，本次未发送。")
        current, key = start()
        write_line(gui, key.hex())
        result = gui.stdout.readline().strip().split()
        if len(result) != 2 or not re.fullmatch("[a-f0-9]{8}", result[0]) or current != original:
            rpc(CANCEL)
            raise Stop("本次传输已停止。")
        fp, packet = result
        if fp == current:
            rpc(CANCEL)
            raise Stop(MESSAGES[SAME])
        phase, _, value = rpc(SUBMIT, packet)
        for _ in range(8):
            if phase != CHECKING:
                break
            phase, _, value = rpc()
        if phase == PROMPT:
            if value != fp.encode("ascii"):
                rpc(CANCEL)
                raise Stop("两端的令牌指纹不一致，已取消。")
            write_line(gui, fp)
            print("USB 传输成功，指纹一致，等待主机确认。", flush=True)
        elif phase not in (APPROVED, SAVED):
            raise Stop(MESSAGES.get(phase, "主机未收到完整的请求。"))
        deadline = time.monotonic()+115
        while phase == PROMPT and time.monotonic() < deadline:
            time.sleep(0.8)
            try:
                phase, _, _ = rpc()
            except Disconnected:
                break   # normal during the save/reboot transition
        if phase in (EXPIRED, CANCELLED, INVALID, FAILED, SAME):
            raise Stop(MESSAGES[phase])
        # Close the fingerprint display if the user has not already dismissed it.
        gui.stdin.close()
        print("正在核对重启后的固件和令牌指纹。", flush=True)
        deadline = time.monotonic() + 70
        while time.monotonic() < deadline:
            time.sleep(1.6)
            try:
                after = boot()
                if after[1] != before[1]:
                    raise Stop("固件已变化，请重新核对主机。")
                state, installed, _ = rpc()
                if after[0] != before[0] and state != LOCKED:
                    if installed == fp and installed != original:
                        print("主机已重启，当前令牌与本次粘贴的短指纹一致，固件版本未变。", flush=True)
                        return
                    raise Stop("重启后的指纹与新值不符。")
                if state in (EXPIRED, CANCELLED, FAILED):
                    raise Stop(MESSAGES[state])
            except Disconnected:
                continue
        raise Stop("暂未核实重启结果，请保留 USB 连接。")

def configure_proxy(address, port_text):
    try:
        host = ipaddress.IPv4Address(address)
        port = int(port_text)
    except ValueError:
        raise Stop("请填写 IPv4 地址和端口。")
    ranges = ["192.168.0.0/16", "10.0.0.0/8", "172.16.0.0/12"]
    if not 1 <= port <= 65535 or not any(host in ipaddress.ip_network(n) for n in ranges):
        raise Stop("请使用局域网 IPv4 地址和有效的端口。")
    before = boot()
    if iris("device-status")["device"]["app_version"] not in PROXY_VERSIONS:
        raise Stop(f"USB 代理功能需要 {PROXY_VERSIONS[0]} 至 {PROXY_VERSIONS[-1]} 版主机应用。")
    def status(packet=None):
        request = ["6", "--payload-hex", packet.hex()] if packet else ["5"]
        data = iris("rpc", SERVICE, *request)["response"]["payload_base64"]
        out = base64.b64decode(data, validate=True)
        if len(out) != 1:
            raise Stop("未能读取主机的配置状态。")
        return out[0]

    messages = {0:"主机没有正在进行的设置。", 1:"请在主机上核对地址并点「确认保存」。",
                2:"正在通过代理测试 Muse 服务端口。", 3:"正在保存至当前 Wi-Fi。",
                4:"已验证 SOCKS5 连接并回读保存的代理设置。", 5:"已取消。", 6:"确认超时。",
                7:"Wi-Fi 或主机状态已改变。", 8:"请在已配对、已连上 Wi-Fi 的主机上关闭其他弹窗。",
                9:"主机未能通过该代理连到 Muse 端口，本次没有写入。", 10:"未能核实保存结果。",
                11:"代理地址或端口无效。", 12:"当前网络已有其他代理，已保留原设置。",
                13:"已保存同一代理，连接测试成功。"}
    if status() in (1, 2, 3):
        raise Stop("已有代理设置请求在处理，请勿重复提交。")
    print(f"当前网络 · SOCKS5 {host}:{port}", flush=True)
    stage = status(host.packed + port.to_bytes(2,"big"))
    deadline = time.monotonic() + 120
    last = None
    while stage in (1, 2, 3) and time.monotonic() < deadline:
        if stage != last:
            print(messages[stage], flush=True)
            last = stage
        time.sleep(0.8)
        stage = status()
    if stage not in (4,13):
        raise Stop(messages.get(stage, "未能确认代理设置。"))
    if boot() != before:
        raise Stop("主机已重启，请核对设置。")
    print(messages[stage], flush=True)


if __name__ == "__main__":
    if len(sys.argv) not in (2,3,5) or not re.fullmatch("[0-9a-f]{32}", sys.argv[1]):
        sys.exit("需要指定目标主机的 USB 设备 ID。")
    device_id = sys.argv[1]
    if (VIBE / PROJECT).resolve() != ROOT:
        sys.exit("请从项目目录启动令牌导入工具。")
    try:
        if sys.argv[2:] == ["--probe"]:
            probe()
        elif sys.argv[2:3] == ["--socks5"] and len(sys.argv) == 5:
            configure_proxy(*sys.argv[3:])
        elif not sys.argv[2:]:
            transfer()
        else:
            raise Stop("参数不正确。")
    except Stop as e:
        sys.exit(str(e))
    except Disconnected:
        sys.exit("未能通过 USB 验证这台主机，请保持主机连接。")
    except (OSError, ValueError, KeyError, IndexError, subprocess.SubprocessError):
        sys.exit("传输未完成，请检查主机连接与本机工具。")
