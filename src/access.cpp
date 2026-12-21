#include "access.h"
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#endif

namespace {
constexpr int iterations = 600000;
constexpr int nonceSize = 12, tagSize = 16, keySize = 32;
const QByteArray keyContext = "AIOA/workspace/v1";
QByteArray randomBytes(int n) {
    QByteArray bytes(n, Qt::Uninitialized);
    auto rng = QRandomGenerator::system();
    for (int i = 0; i < n; ++i)
        bytes[i] = char(rng->generate() & 0xff);
    return bytes;
}
void check(bool ok) {
    if (!ok)
        throw QString("密码错误或加密数据损坏。");
}
#ifdef Q_OS_WIN
struct Provider {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    ~Provider() {
        if (key)
            BCryptDestroyKey(key);
        if (alg)
            BCryptCloseAlgorithmProvider(alg, 0);
    }
};
PUCHAR bytes(QByteArray &b) {
    return reinterpret_cast<PUCHAR>(b.data());
}
#endif
QByteArray derive(const QString &password, QByteArray salt) {
    auto input = password.toUtf8();
    QByteArray out(keySize, Qt::Uninitialized);
#ifdef Q_OS_WIN
    Provider provider;
    check(BCryptOpenAlgorithmProvider(&provider.alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                      BCRYPT_ALG_HANDLE_HMAC_FLAG) == 0);
    check(BCryptDeriveKeyPBKDF2(provider.alg, bytes(input), input.size(), bytes(salt), salt.size(), iterations,
                                bytes(out), keySize, 0) == 0);
#else
    check(PKCS5_PBKDF2_HMAC(input.constData(), input.size(),
                            reinterpret_cast<const unsigned char *>(salt.constData()), salt.size(), iterations,
                            EVP_sha256(), keySize, reinterpret_cast<unsigned char *>(out.data())) == 1);
#endif
    input.fill(0);
    return out;
}

// A sealed value is nonce || ciphertext || authentication tag, bound to its use or record ID.
QByteArray crypt(bool encrypt, QByteArray key, QByteArray data, QByteArray context) {
    check(key.size() == keySize && (encrypt || data.size() > nonceSize + tagSize));
    auto nonce = encrypt ? randomBytes(nonceSize) : data.left(nonceSize);
    QByteArray tag = encrypt ? QByteArray(tagSize, 0) : data.right(tagSize);
    if (!encrypt)
        data = data.mid(nonceSize, data.size() - nonceSize - tagSize);
    QByteArray out(data.size(), Qt::Uninitialized);
#ifdef Q_OS_WIN
    Provider provider;
    check(BCryptOpenAlgorithmProvider(&provider.alg, BCRYPT_AES_ALGORITHM, nullptr, 0) == 0);
    check(BCryptSetProperty(provider.alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM,
                            sizeof(BCRYPT_CHAIN_MODE_GCM), 0) == 0);
    check(BCryptGenerateSymmetricKey(provider.alg, &provider.key, nullptr, 0, bytes(key), key.size(), 0) == 0);
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce = bytes(nonce);
    auth.cbNonce = nonceSize;
    auth.pbTag = bytes(tag);
    auth.cbTag = tagSize;
    auth.pbAuthData = bytes(context);
    auth.cbAuthData = context.size();
    ULONG count = 0;
    auto transform = encrypt ? BCryptEncrypt : BCryptDecrypt;
    check(transform(provider.key, bytes(data), data.size(), &auth, nullptr, 0, bytes(out), out.size(), &count,
                    0) == 0 &&
          count == data.size());
#else
    auto bytes = [](QByteArray &b) { return reinterpret_cast<unsigned char *>(b.data()); };
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> cipher(EVP_CIPHER_CTX_new(),
                                                                           EVP_CIPHER_CTX_free);
    auto ctx = cipher.get();
    check(ctx && EVP_CipherInit_ex(ctx, EVP_aes_256_gcm(), nullptr, bytes(key), bytes(nonce), encrypt) == 1);
    int count = 0;
    check(EVP_CipherUpdate(ctx, nullptr, &count, bytes(context), context.size()) == 1);
    check(EVP_CipherUpdate(ctx, bytes(out), &count, bytes(data), data.size()) == 1);
    if (!encrypt)
        check(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, tagSize, tag.data()) == 1);
    int tail = 0;
    check(EVP_CipherFinal_ex(ctx, bytes(out) + count, &tail) == 1);
    if (encrypt)
        check(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, tagSize, tag.data()) == 1);
#endif
    return encrypt ? nonce + out + tag : out;
}
QByteArray load(const QString &path) {
    QFile file(path);
    if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 4096)
        throw QString("无法读取工作区权限文件。");
    return file.readAll();
}
QByteArray wrap(const QString &path, const QString &password, const QByteArray &key) {
    auto salt = randomBytes(16);
    auto blob = crypt(true, derive(password, salt), key, keyContext);
    auto doc = QJsonDocument(QJsonObject{{"version", 1},
                                         {"salt", QString::fromLatin1(salt.toBase64())},
                                         {"wrapped", QString::fromLatin1(blob.toBase64())}})
                   .toJson(QJsonDocument::Compact);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(doc) != doc.size() || !f.commit())
        throw QString("无法保存工作区权限文件，请检查目录写权限。");
    return doc;
}
QByteArray unwrap(const QByteArray &content, const QString &password) {
    auto obj = QJsonDocument::fromJson(content).object();
    auto salt = QByteArray::fromBase64(obj.value("salt").toString().toLatin1());
    auto blob = QByteArray::fromBase64(obj.value("wrapped").toString().toLatin1());
    check(obj.value("version").toInt() == 1 && salt.size() == 16 &&
          blob.size() == nonceSize + keySize + tagSize);
    return crypt(false, derive(password, salt), blob, keyContext);
}
QJsonObject privateFields(QJsonObject &obj) {
    QJsonObject hidden;
    for (auto group : {"需求信息", "建单信息", "评审意见"}) {
        auto values = obj.value(group).toObject();
        QJsonObject part;
        for (const auto &name : values.keys())
            if (Access::financial(name)) {
                // Qt 5.15.2 take() can null a value in shared copies, including the caller's record.
                part.insert(name, values.value(name));
                values.remove(name);
            }
        if (!part.isEmpty()) {
            hidden.insert(group, part);
            obj.insert(group, values);
        }
    }
    return hidden;
}
} // namespace
bool Access::financial(QString field) {
    static const QRegularExpression spaces(R"(\s+)");
    field.remove(spaces);
    return field.contains("金额") || field.contains("金額") || field.contains("单价") ||
           field.contains("合同价") || field.contains("订单价值") || field == "发货款" || field == "预付款" ||
           field == "结算价" || field == "核算价" || field.contains("改制成本");
}
void Access::lock() {
    key.fill(0);
    key.clear();
    root.clear();
    envelope.clear();
}
bool Access::current(const QString &dir) const {
    if (!active() || root != dir)
        return false;
    try {
        return load(QDir(dir).filePath(fileName())) == envelope;
    } catch (const QString &) {
        return false;
    }
}
void Access::require(const QString &dir) const {
    if (!current(dir))
        throw QString("需要验证当前工作区管理员身份。");
}
void Access::unlock(const QString &dir, const QString &password) {
    lock();
    if (dir.isEmpty() || !QDir(dir).exists())
        throw QString("无法访问工作区。");
    const auto path = QDir(dir).filePath(fileName());
    QLockFile guard(path + ".lock");
    if (!guard.tryLock(1800))
        throw QString("工作区权限文件正在使用或目录不可写。");
    if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) {
        envelope = load(path);
        key = unwrap(envelope, password);
    } else {
        // Never silently reset a workspace that already contains protected records.
        check(derive(password, "AIOA/initial-access/v1").toHex() ==
              "565bf56e1bd6163542836610f8947b160dbd269ce3afda3396143073f0e1bafc");
        for (auto name : QDir(dir).entryList({"review-*.json"}, QDir::Files | QDir::NoSymLinks)) {
            QFile file(QDir(dir).filePath(name));
            if (!file.open(QIODevice::ReadOnly) || file.read(8 * 1024 * 1024).contains("加密金额"))
                throw QString("工作区权限文件缺失，请先从备份还原 aioa-access.json。");
        }
        auto fresh = randomBytes(keySize);
        envelope = wrap(path, password, fresh);
        key = fresh;
    }
    root = dir;
}
void Access::changePassword(const QString &dir, const QString &oldPassword, const QString &password) {
    const auto path = QDir(dir).filePath(fileName());
    QLockFile guard(path + ".lock");
    if (!guard.tryLock(1800))
        throw QString("权限文件正在使用。");
    require(dir);
    check(unwrap(envelope, oldPassword) == key);
    if (password.size() < 4 || password.size() > 128 || password == oldPassword)
        throw QString("请设置不同于当前密码的 4 至 128 位新密码。");
    envelope = wrap(path, password, key);
}
QJsonObject Access::protect(QJsonObject obj) const {
    check(active());
    auto inner = privateFields(obj);
    if (!inner.isEmpty()) {
        auto context = "AIOA/record/" + obj.value("评审单号").toString().toUtf8();
        auto sealed = crypt(true, key, QJsonDocument(inner).toJson(QJsonDocument::Compact), context);
        obj.insert("加密金额", QString::fromLatin1(sealed.toBase64()));
    }
    return obj;
}
QJsonObject Access::open(QJsonObject obj) const {
    if (!active())
        privateFields(obj);
    auto sealed = obj.value("加密金额").toString();
    obj.remove("加密金额");
    if (active() && !sealed.isEmpty()) {
        auto context = "AIOA/record/" + obj.value("评审单号").toString().toUtf8();
        auto inner =
            QJsonDocument::fromJson(crypt(false, key, QByteArray::fromBase64(sealed.toLatin1()), context))
                .object();
        for (auto group : inner.keys()) {
            auto values = obj.value(group).toObject(), part = inner.value(group).toObject();
            for (auto field : part.keys())
                values.insert(field, part.value(field));
            obj.insert(group, values);
        }
    }
    return obj;
}
