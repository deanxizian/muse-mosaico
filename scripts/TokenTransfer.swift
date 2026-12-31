// Only fingerprints, ephemeral public keys, and sealed packets cross the pipe.
// No direct pasteboard access. The user selects what to paste into the secure field.
import AppKit
import CryptoKit

@main
enum Transfer {
    static func emit(_ text: String) {
        print(text)
        fflush(stdout)
    }

    static func main() {
        let test = CommandLine.arguments.dropFirst().first == "--probe"
        if test {
            guard let s = readLine(), let key = Data(publicKeyHex: s),
                  let packet = try? seal(Data(repeating: 33, count: 48), for: key)
            else { exit(1) }
            emit(packet.hex)
            return
        }
        guard isatty(fileno(stdout)) == 0, let target = readLine(), target.count == 6,
              target.allSatisfy({ $0.isHexDigit }) else { exit(2) }
        let app = NSApplication.shared
        app.setActivationPolicy(.accessory)
        let menu = NSMenu()
        let edit = NSMenu(title:"编辑")
        edit.addItem(withTitle:"粘贴",action:#selector(NSText.paste(_:)),keyEquivalent:"v")
        edit.addItem(withTitle:"全选",action:#selector(NSText.selectAll(_:)),keyEquivalent:"a")
        let item = NSMenuItem()
        menu.addItem(item)
        item.submenu = edit
        app.mainMenu = menu
        app.activate(ignoringOtherApps: true)
        var error = false
        while true {
            let panel = NSAlert()
            panel.messageText = "用 USB 导入 Muse SDK Token"
            panel.informativeText = (error ? "格式不符，请重新复制完整的 48 位令牌。\n\n" : "") +
                "目标为 Mosaico · \(target)。请粘贴从 gadgets.muse.ai 保存的 SDK Token。本机加密后通过 USB 发送，确认保存后主机会重启。"
            let field = TokenField(frame:NSRect(x:0, y:0, width:392, height:28))
            field.placeholderString = "mgst_ 开头的 48 位 SDK Token"
            field.font = NSFont.systemFont(ofSize:15)
            panel.accessoryView = field
            panel.addButton(withTitle:"发送到主机")
            panel.addButton(withTitle:"取消").keyEquivalent = "\u{1b}"
            panel.window.initialFirstResponder = field
            panel.window.level = .floating
            guard panel.runModal() == .alertFirstButtonReturn else {
                field.stringValue = ""
                emit("cancel")
                return
            }
            var value = field.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
            field.stringValue = ""
            guard evaluate(value, against: "") != "invalid-format" else { error = true; continue }
            // Start the device expiry clock only when the user is ready.
            emit("ready")
            guard let pub = readLine(), let key = Data(publicKeyHex: pub) else { exit(3) }
            var bytes = Data(value.utf8)
            value = ""
            let fp = Data(SHA256.hash(data: bytes).prefix(4)).hex
            guard let packet = try? seal(bytes, for: key), packet.count == 108 else { exit(4) }
            bytes.resetBytes(in: 0..<bytes.count)
            emit(fp + " " + packet.hex)
            break
        }
        guard let ready = readLine(), ready.utf8.count == 8,
              ready.allSatisfy({ $0.isHexDigit }) else { return }
        let notice = NSAlert()
        notice.messageText = "请在 Mosaico 上确认保存"
        notice.informativeText = "请核对主机与这里的令牌指纹。一致时点主机上的「确认保存」，不一致请点「取消」。90 秒内未确认会自动取消。"
        let code = NSTextField(labelWithString: ready)
        code.font = .monospacedSystemFont(ofSize: 30, weight: .medium)
        code.frame = NSRect(x: 0, y: 0, width: 366, height: 48)
        code.alignment = .center
        notice.accessoryView = code
        notice.addButton(withTitle:"隐藏提示")
        notice.window.level = .floating
        DispatchQueue.global().async {
            _ = readLine()
            DispatchQueue.main.async { NSApplication.shared.stopModal() }
        }
        app.activate(ignoringOtherApps: true)
        notice.runModal()
    }
}
