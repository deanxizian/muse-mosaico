import AppKit
import CryptoKit

func evaluate(_ raw: String, against expected: String) -> String {
    let token = raw.trimmingCharacters(in: .whitespacesAndNewlines)
    guard token.utf8.count == 48, token.hasPrefix("mgst_"),
          token.utf8.dropFirst(5).allSatisfy({ (65...90).contains($0) || (97...122).contains($0) ||
              (48...57).contains($0) || $0 == 95 || $0 == 45 }),
          let last = token.last, "AEIMQUYcgkosw048".contains(last) else { return "invalid-format" }
    let fp = SHA256.hash(data: Data(token.utf8)).prefix(4).map { String(format: "%02x", $0) }.joined()
    return fp == expected ? "match" : "mismatch"
}

final class TokenField: NSSecureTextField {
    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        if event.modifierFlags.intersection(.deviceIndependentFlagsMask) == .command {
            switch event.charactersIgnoringModifiers {
            case "v": currentEditor()?.paste(nil); return true
            case "a": selectText(nil); return true
            default: break
            }
        }
        return super.performKeyEquivalent(with: event)
    }
}
