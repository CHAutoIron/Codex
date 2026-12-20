#include "security.h"
#ifdef Q_OS_WIN
#include <windows.h>

#include <bcrypt.h>
#include <wincred.h>
#include <wincrypt.h>
#else
#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#endif

namespace Security {
QString encrypt(const QString &value, const QJsonObject &key) {
    QString pub = key.value("rsa_pub").toString();
    pub.remove("-----BEGIN PUBLIC KEY-----").remove("-----END PUBLIC KEY-----");
    const auto der = QByteArray::fromBase64(pub.toLatin1());
    if (der.isEmpty() || !key.value("rsa_code").isString() || !key.value("rsa_flag").isString())
        throw QString("OA 未提供完整 RSA 参数。");
    QByteArray input = (value + key.value("rsa_code").toString()).toUtf8(), out;
    bool ok = false;
#ifdef Q_OS_WIN
    CERT_PUBLIC_KEY_INFO *info = nullptr;
    DWORD bytes = 0;
    if (CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO,
                            reinterpret_cast<const BYTE *>(der.constData()), DWORD(der.size()),
                            CRYPT_DECODE_ALLOC_FLAG, nullptr, &info, &bytes)) {
        BCRYPT_KEY_HANDLE handle = nullptr;
        if (CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, info, 0, nullptr, &handle)) {
            ULONG n = 0;
            auto p = reinterpret_cast<PUCHAR>(input.data());
            if (BCryptEncrypt(handle, p, ULONG(input.size()), nullptr, nullptr, 0, nullptr, 0, &n,
                              BCRYPT_PAD_PKCS1) == 0 &&
                n > 11 && n <= 8192 && input.size() <= n - 11) {
                out.resize(n);
                ok = BCryptEncrypt(handle, p, ULONG(input.size()), nullptr, nullptr, 0,
                                   reinterpret_cast<PUCHAR>(out.data()), n, &n, BCRYPT_PAD_PKCS1) == 0;
                out.resize(n);
            }
            BCryptDestroyKey(handle);
        }
        LocalFree(info);
    }
    SecureZeroMemory(input.data(), size_t(input.size()));
#else
    auto p = reinterpret_cast<const unsigned char *>(der.constData());
    auto pk = d2i_PUBKEY(nullptr, &p, der.size());
    if (pk) {
        auto ctx = EVP_PKEY_CTX_new(pk, nullptr);
        size_t n = 0;
        auto data = reinterpret_cast<const unsigned char *>(input.constData());
        if (ctx && EVP_PKEY_encrypt_init(ctx) > 0 && EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_PADDING) > 0 &&
            EVP_PKEY_encrypt(ctx, nullptr, &n, data, input.size()) > 0 && n <= 8192) {
            out.resize(qsizetype(n));
            ok = EVP_PKEY_encrypt(ctx, reinterpret_cast<unsigned char *>(out.data()), &n, data, input.size()) >
                 0;
            out.resize(qsizetype(n));
        }
        EVP_PKEY_CTX_free(ctx);
        EVP_PKEY_free(pk);
    }
    OPENSSL_cleanse(input.data(), size_t(input.size()));
#endif
    if (!ok)
        throw QString("无法加密登录数据，请核对 OA 公钥格式及账号和密码长度。");
    return QString::fromLatin1(out.toBase64()) + key.value("rsa_flag").toString();
}
#ifdef Q_OS_WIN
static std::wstring target(const QString &origin, const QString &user) {
    return (QString("AIOA/") +
            QString::fromLatin1(
                QCryptographicHash::hash((origin + "\n" + user).toUtf8(), QCryptographicHash::Sha256).toHex()))
        .toStdWString();
}
bool save(const QString &origin, const QString &user, const QString &password) {
    auto name = target(origin, user);
    auto id = user.toStdWString();
    auto data = password.toUtf8();
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = name.data();
    cred.UserName = id.data();
    cred.CredentialBlob = reinterpret_cast<BYTE *>(data.data());
    cred.CredentialBlobSize = DWORD(data.size());
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    bool ok = CredWriteW(&cred, 0);
    SecureZeroMemory(data.data(), size_t(data.size()));
    return ok;
}
QString read(const QString &origin, const QString &user) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(target(origin, user).c_str(), CRED_TYPE_GENERIC, 0, &cred))
        return {};
    QString result =
        QString::fromUtf8(reinterpret_cast<const char *>(cred->CredentialBlob), cred->CredentialBlobSize);
    CredFree(cred);
    return result;
}
bool forget(const QString &origin, const QString &user) {
    return CredDeleteW(target(origin, user).c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}
#else
bool save(const QString &, const QString &, const QString &) {
    return false;
}
QString read(const QString &, const QString &) {
    return {};
}
bool forget(const QString &, const QString &) {
    return true;
}
#endif
} // namespace Security
