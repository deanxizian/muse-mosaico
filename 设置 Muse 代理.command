#!/bin/bash
set -eo pipefail
cd "$(dirname "$0")"
if [[ "$#" == 2 ]]; then
  exec ./scripts/usb-mosaico.sh --socks5 "$1" "$2"
fi
# Show an editable address. This does not start or change the system proxy.
iface="$(/sbin/route -n get default 2>/dev/null | awk '/interface:/{print $2; exit}')" || iface=""
ip="$(/usr/sbin/ipconfig getifaddr "$iface" 2>/dev/null)" || ip=""
endpoint="$(/usr/bin/osascript - "$ip" <<'APPLESCRIPT'
on run argv
    set guess to item 1 of argv
    if guess is not "" then set guess to guess & ":6153"
    set target to display dialog "请输入主机可访问的 SOCKS5 局域网地址和端口。请在 Mosaico 上核对并确认，仅更新当前 Wi-Fi。" default answer guess with title "Mosaico · SOCKS5" buttons {"取消", "发送到主机"} default button "发送到主机" cancel button "取消"
    return text returned of target
end run
APPLESCRIPT
)" || exit 0
if [[ ! "$endpoint" =~ ^[0-9.]+:[0-9]+$ ]]; then echo "请输入 IP 地址和端口，例如 192.168.1.2:6153"; exit 1; fi
exec ./scripts/usb-mosaico.sh --socks5 "${endpoint%:*}" "${endpoint##*:}"
