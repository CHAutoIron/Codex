#include "update.h"
#include "ziparchive.h"
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#else
#include <openssl/evp.h>
#include <openssl/x509.h>
#endif

namespace Update {
QString channel() {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    return "Win7-x64";
#else
    return "Windows-x64";
#endif
}
bool allowed(QString path) {
    const QString server = "//192.168.2.36/";
    if (!path.startsWith(server) || path.toUtf8().size() >= 2048 ||
        path.contains(QRegularExpression(R"([\\:*?"<>|\x00-\x1f])")))
        return false;
    if (path.endsWith('/'))
        path.chop(1);
    const auto parts = path.mid(server.size()).split('/');
    for (const auto &part : parts)
        if (part.isEmpty() || part.endsWith('.') || part.endsWith(' '))
            return false;
    return true;
}
static bool verify(QByteArray data, QByteArray signature) {
    auto der = QByteArray::fromBase64(
        "MIIBojANBgkqhkiG9w0BAQEFAAOCAY8AMIIBigKCAYEApWk4dKaRwiKZln/"
        "FVKeue5eoqGtXCf7IlQpm0VdxWPtARTyrJ907SPpiRV+"
        "wDqbWrTz1ZN1kviTTIQDcFkwbljSjm8zog24vuspqasMaWOrAPdOyIR6c10e9lWFmiq8h5DKdje7D6vWCCG8cU6ZCCHVRn29ytZb2Q"
        "gAU6TWVkiej3L8kiv+Jc+RZILPBSdQCEpy0jdr2TpfoDkL+"
        "9HsO0VmOxuTnOXMPJRYll1WnLRkIqr2DthI0i6qEpkZ478cylDJZG3pMZnW21gQDZ0isuERCbUkSSIFgamI5JlXHXCIHkJlHUHpgQN"
        "69BS6Iv26apBX9LFGH4XVTWl0t9biSpz0kzySa1fxRignxVgy4RXH16yBIgBuPbMBXhTqz/1S7B3XeZ/"
        "zmHnFcAn843NhoDag+q9qMKMsMhO3kYMDkYl5HqeDdi+t5pnzc9GvaCiFjukdt+4fdGYPB/"
        "4UOxsJW+W7hEOrOPXOYif0x5RE0wJ7Gsih3WnRHWWMLLxLj6tRlAgMBAAE=");
    bool ok = false;
#ifdef Q_OS_WIN
    CERT_PUBLIC_KEY_INFO *info = nullptr;
    DWORD size = 0;
    if (CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO,
                            reinterpret_cast<const BYTE *>(der.constData()), DWORD(der.size()),
                            CRYPT_DECODE_ALLOC_FLAG, nullptr, &info, &size)) {
        BCRYPT_KEY_HANDLE key = nullptr;
        if (CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, info, 0, nullptr, &key)) {
            auto hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
            BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
            ok = BCryptVerifySignature(key, &padding, reinterpret_cast<PUCHAR>(hash.data()), hash.size(),
                                       reinterpret_cast<PUCHAR>(signature.data()), signature.size(),
                                       BCRYPT_PAD_PKCS1) == 0;
            BCryptDestroyKey(key);
        }
        LocalFree(info);
    }
#else
    auto ptr = reinterpret_cast<const unsigned char *>(der.constData());
    auto key = d2i_PUBKEY(nullptr, &ptr, der.size());
    auto ctx = EVP_MD_CTX_new();
    ok = key && ctx && EVP_DigestVerifyInit(ctx, nullptr, EVP_sha256(), nullptr, key) == 1 &&
         EVP_DigestVerify(ctx, reinterpret_cast<const unsigned char *>(signature.constData()), signature.size(),
                          reinterpret_cast<const unsigned char *>(data.constData()), data.size()) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
#endif
    return ok;
}
static QByteArray read(QString path, int limit) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto data = file.read(limit + 1);
    return data.size() > limit ? QByteArray() : data;
}
static QJsonObject manifest(const QByteArray &data, const QByteArray &sig, const QString &version) {
    if (data.isEmpty() || data.size() > 65536 || sig.size() != 384 || !verify(data, sig))
        return {};
    auto json = QJsonDocument::fromJson(data).object();
    if (json.value("version") != version || json.value("channel") != channel())
        return {};
    auto files = json.value("files").toObject();
    if (!files.contains("AIOA.exe") || !files.contains("config/fields.json") ||
        !files.contains("platforms/qwindows.dll"))
        return {};
    static const QRegularExpression safe(R"(^[A-Za-z0-9_-][A-Za-z0-9_.+-]*(/[A-Za-z0-9_-][A-Za-z0-9_.+-]*)*$)");
    for (auto name : files.keys())
        if (!safe.match(name).hasMatch() || files.value(name).toString().size() != 64)
            return {};
    return files;
}
static bool valid(const QDir &dir, const QJsonObject &files) {
    if (files.isEmpty())
        return false;
    for (auto name : files.keys()) {
        QFile file(dir.filePath(name));
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || !hash.addData(&file) ||
            hash.result().toHex() != files.value(name).toString().toLatin1())
            return false;
    }
    return true;
}
static bool installed(const QDir &dir, const QString &version) {
    auto files =
        manifest(read(dir.filePath("update.json"), 65536), read(dir.filePath("update.sig"), 512), version);
    if (!valid(dir, files))
        return false;
    // Do not load extra DLLs or plugin configuration from a modified local cache.
    QDirIterator it(dir.path(), QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        auto relative = dir.relativeFilePath(it.next());
        if (relative != "update.json" && relative != "update.sig" && !files.contains(relative))
            return false;
    }
    return true;
}
struct Release {
    QString path, name, version;
    bool zipped;
};
static bool stage(const Release &release, const QDir &dest) {
    QDir src(release.path);
    QByteArray bytes;
    std::unique_ptr<ZipArchive> archive;
    if (release.zipped) {
        bytes = read(release.path, 64 * 1024 * 1024);
        archive = std::make_unique<ZipArchive>(bytes);
    }
    auto part = [&](const QString &name, int limit) {
        return archive ? archive->part(release.name + "/" + name) : read(src.filePath(name), limit);
    };
    const auto data = part("update.json", 65536), sig = part("update.sig", 512);
    const auto files = manifest(data, sig, release.version);
    if (files.isEmpty())
        return false;
    auto write = [&](const QString &name, const QByteArray &content) {
        QFile out(dest.filePath(name));
        if (!QDir().mkpath(QFileInfo(out).path()) || !out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return false;
        return out.write(content) == content.size() && out.flush();
    };
    int budget = 64 * 1024 * 1024;
    for (const auto &name : files.keys()) {
        const auto content = part(name, budget);
        if (content.isEmpty() || content.size() > budget ||
            QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex() !=
                files.value(name).toString().toLatin1() ||
            !write(name, content))
            return false;
        budget -= int(content.size());
    }
    return write("update.json", data) && write("update.sig", sig);
}
static bool install(const Release &release, const QDir &cache) {
    if (!cache.mkpath("."))
        return false;
    QLockFile lock(cache.filePath(release.name + ".lock"));
    if (!lock.tryLock())
        return false;
    QDir dest(cache.filePath(release.name));
    if (dest.exists() && installed(dest, release.version))
        return true;
    QTemporaryDir temp(cache.filePath(".pending-XXXXXX"));
    if (!temp.isValid() || !stage(release, QDir(temp.path())))
        return false;
    if (dest.exists() && !QDir().rename(dest.path(), dest.path() + ".invalid-" +
                                                         QUuid::createUuid().toString(QUuid::WithoutBraces)))
        return false;
    if (!QDir().rename(temp.path(), dest.path()))
        return false;
    temp.setAutoRemove(false);
    return true;
}
// A local pass verifies the cache even if the share is offline. Remote files are never executed in place.
QString latest(QString root, QString current, QString cache) {
    const bool local = root == cache;
    const auto base = QVersionNumber::fromString(current).normalized();
    const QRegularExpression pattern("^AIOA-V([0-9]{1,6}\\.[0-9]{1,6}\\.[0-9]{1,6}(?:\\.[0-9]{1,6})?)-" +
                                     channel() + "$");
    QList<Release> choices;
    QDir folder(root);
    for (const auto &info : folder.entryInfoList({"AIOA-V*"}, QDir::Dirs | QDir::Files | QDir::NoSymLinks)) {
        const bool zip = info.isFile();
        if (zip && (local || info.suffix().toLower() != "zip"))
            continue;
        auto name = zip ? info.completeBaseName() : info.fileName();
        auto ver = pattern.match(name).captured(1);
        if (!ver.isEmpty() && QVersionNumber::fromString(ver).normalized() > base)
            choices.append(Release{info.absoluteFilePath(), name, ver, zip});
    }
    std::sort(choices.begin(), choices.end(), [](const Release &a, const Release &b) {
        return QVersionNumber::fromString(a.version) > QVersionNumber::fromString(b.version);
    });
    for (const auto &release : std::as_const(choices)) {
        QDir dest(QDir(cache).filePath(release.name));
        try {
            if (local ? installed(dest, release.version) : install(release, QDir(cache)))
                return dest.filePath("AIOA.exe");
        } catch (const QString &) {
            // A damaged or partially copied archive must not block the next valid release.
        }
    }
    return {};
}
void fetch(QString workspace, QString cache, QString current) {
    auto root = QString::fromUtf8(read(QDir(workspace).filePath("aioa-updates.txt"), 2048)).trimmed();
    if (allowed(root))
        latest(root, current, cache);
}
} // namespace Update
