import Foundation
import CryptoKit

extension Data {
    var hex: String { map { String(format: "%02x", $0) }.joined() }
    init?(publicKeyHex s: String) {
        let b = Array(s.utf8)
        guard b.count == 64 else { return nil }
        var result = Data()
        for i in stride(from: 0, to: b.count, by: 2) {
            guard let a = UInt8(String(decoding: b[i...i+1], as: UTF8.self), radix: 16) else { return nil }
            result.append(a)
        }
        self = result
    }
}

func seal(_ credential: Data, for device: Data) throws -> Data {
    let key = Curve25519.KeyAgreement.PrivateKey()
    let peer = try Curve25519.KeyAgreement.PublicKey(rawRepresentation: device)
    let secret = try key.sharedSecretFromKeyAgreement(with: peer)
    let aes = secret.hkdfDerivedSymmetricKey(using: SHA256.self, salt: device,
        sharedInfo: Data("Muse-Mosaico SDK USB v1".utf8), outputByteCount: 32)
    let sender = key.publicKey.rawRepresentation
    let sealed = try AES.GCM.seal(credential, using: aes, authenticating: sender)
    return sender + Data(sealed.nonce) + sealed.ciphertext + sealed.tag
}
