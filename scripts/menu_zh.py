"""Localize the Mosaico forms without changing SDK keys, protocol values or user data."""
import json
import re

# Only UI literals in the text editor, Wi-Fi, Muse and Bluetooth implementations.
MENU = {
    "Show": "显示", "Hide": "隐藏", "Password": "密码", "New password": "新密码",
    "Other network": "其他网络", "Other network...": "其他网络", "Network name": "网络名称",
    "Empty if it's open": "开放网络可留空", "Host name or IP": "主机名或 IP", "Optional": "选填",
    "Proxy server": "代理服务器", "Proxy port": "代理端口", "Proxy username": "代理用户名",
    "Proxy password": "代理密码", "Change password": "更改密码", "Forget network": "忽略此网络",
    "Configure Proxy": "代理方式", "Network": "网络与代理", "Server": "服务器",
    "Port": "端口", "Username": "用户名", "Save": "保存", "Off": "关闭",
    "Manual: HTTP CONNECT": "HTTP CONNECT", "Manual: SOCKS5": "SOCKS5",
    "Invalid; select mode": "请选择代理方式", "Tap again to forget": "再次点击确认忽略",
    "Check server, port and authentication": "请检查地址、端口和认证信息",
    "Saving...": "正在保存", "Busy or network forgotten; try again": "网络不可用",
    "Saved": "已保存", "Save failed; try again": "保存失败", "Saved networks": "已保存的网络",
    "Edit": "编辑网络与代理", "Connected": "已连接", "Hidden": "隐藏网络",
    "saved": "已保存", "secured": "加密", "open": "开放", "saved  ": "已保存  ", "open  ": "开放  ",
    "No networks found": "未发现网络", "Set up with phone": "手机配网",
    "Pauses Muse for up to 3 minutes.": "配网期间会暂停 Muse", "  Scan for networks": "  扫描网络",
    "Scanning...": "正在扫描", "MAC address": "MAC 地址", "Wi-Fi is off": "Wi-Fi 已关闭",
    "No saved networks. Scan and pick one.": "暂无已保存的网络",
    "Joining %s\n%s": "正在连接 %s\n%s", "Connected to %s\n%s": "%s\n%s",
    "Connected to %s\n%s  -  %d dBm": "%s\n%s  /  %d dBm",
    "No saved network nearby\nLooking again within a minute": "附近没有已保存的网络",
    "Couldn't join %s\n%s": "无法连接 %s\n%s",
    "Muse server": "Muse 服务器", "VM ID": "实例 ID", "Device token": "设备令牌",
    "SDK token": "SDK 令牌", "Empty keeps the current one; a new one restarts": "更换后自动重启",
    "Empty for the default": "留空使用默认值", "Empty keeps the current one": "留空保留原值",
    "Test connection": "测试连接", "not paired": "未配对", "paired": "已配对",
    "paired with another SDK token, pair again to use this one": "令牌已更换，需重新配对",
    "Muse app: %s\n%s": "%s  /  %s", "Not allowed": "地址不可用", "Not set": "未设置",
    "Not saved": "未保存", "Set here": "本机设置", "Set": "已设置", "Not a token": "令牌无效",
    "Bluetooth": "蓝牙配对", "Phone setup": "手机配对", "Reset pairing": "重置配对与 Wi-Fi",
    "Forget paired phones": "清除蓝牙配对", "Resetting...": "正在重置",
    "Tap again to reset": "再次点击清除配对与 Wi-Fi", "Visible as %s": "可被发现\n%s",
    "Phone connected\n%s": "手机已连接\n%s", "Paired": "已配对", "Waiting for pairing": "等待配对",
}

def translate(body):
    start = body.index("static void on_text_show(")
    end = body.index("static void tick_ble(")
    end = body.index("\n}", end)
    forms = body[start:end]
    for key, value in MENU.items():
        if re.findall(r"%[a-z]", key) != re.findall(r"%[a-z]", value):
            raise ValueError(f"Conversion mismatch for {key!r}")
        src, dst = (json.dumps(x, ensure_ascii=False) for x in (key, value))
        if src not in forms:
            raise ValueError(f"Missing control {key!r}")
        forms = forms.replace(src, dst)
    forms = forms.replace('page(tile, "Muse",', 'page(tile, "Muse 账号",')
    return body[:start] + forms + body[end:]
