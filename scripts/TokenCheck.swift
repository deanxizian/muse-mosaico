// Offline short fingerprint comparison. Input is a public short fingerprint.
import AppKit
import CryptoKit

@main
enum Check {
  static func main() {
    if CommandLine.arguments.dropFirst().first == "--test" {
        let sample = "mgst_" + String(repeating:"A",count:43)
        let fp = SHA256.hash(data: Data(sample.utf8)).prefix(4).map {String(format:"%02x",$0)}.joined()
        precondition(evaluate("  "+sample+"\n", against: fp) == "match")
        precondition(evaluate(String(sample.dropLast())+"E", against: fp) == "mismatch")
        precondition(evaluate(String(sample.dropLast()), against: fp) == "invalid-format")
        precondition(evaluate(sample+"x", against: fp) == "invalid-format")
        precondition(evaluate(String(sample.dropLast())+"!", against:fp) == "invalid-format")
        print("offline checks OK")
        exit(0)
    }
    guard let fp = readLine()?.lowercased(), fp.count == 8, fp.allSatisfy({ $0.isHexDigit }) else {
        print("missing-fingerprint")
        exit(2)
    }
    let app = NSApplication.shared
    app.setActivationPolicy(.accessory)
    let menu = NSMenu()
    let edit = NSMenu(title:"编辑")
    edit.addItem(withTitle:"粘贴",action:#selector(NSText.paste(_:)),keyEquivalent:"v")
    edit.addItem(withTitle:"全选",action:#selector(NSText.selectAll(_:)),keyEquivalent:"a")
    let item=NSMenuItem()
    menu.addItem(item)
    item.submenu=edit
    app.mainMenu=menu
    app.activate(ignoringOtherApps: true)
    var error = false
    while true {
        let panel=NSAlert()
        panel.messageText="核对 Mosaico 的 SDK Token"
        panel.informativeText=(error ? "格式不符，请检查是否复制了完整的 48 位令牌。\n\n" : "") +
            "请粘贴从 gadgets.muse.ai 保存的完整令牌。只在本机与最近一次配对的指纹比对，不联网，不保存令牌，也不修改设备。"
        let field=TokenField(frame:NSRect(x:0, y:0, width:382,height:28))
        field.placeholderString="mgst_ 开头的 48 位 SDK Token"
        field.font=NSFont.systemFont(ofSize:15)
        field.focusRingType = .exterior
        panel.accessoryView=field
        panel.addButton(withTitle:"本机核对")
        panel.addButton(withTitle:"取消").keyEquivalent="\u{1b}"
        panel.window.initialFirstResponder=field
        panel.window.level = .floating
        let answer=panel.runModal()
        if answer != .alertFirstButtonReturn { field.stringValue=""; print("cancelled"); break }
        let outcome=evaluate(field.stringValue, against:fp)
        field.stringValue=""
        if outcome == "invalid-format" { error=true;continue }
        print(outcome)
        fflush(stdout)
        let notice=NSAlert()
        notice.messageText = outcome == "match" ? "令牌指纹一致" : "令牌不一致"
        notice.informativeText = outcome == "match" ?
            "最近配对的令牌与这次粘贴的短指纹相同。请保留现有配置，下一步检查令牌状态和账号。" :
            "主机配对时使用的令牌与这次粘贴的令牌不同。主机尚未修改。"
        notice.addButton(withTitle:"好")
        notice.window.level = .floating
        notice.runModal()
        break
    }

  }
}
