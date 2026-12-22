#include "update.h"
// Run against the parent directory of the signed release, without executing the staged files.
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 3)
        return 1;
    QTemporaryDir cache;
    const auto source = app.arguments().at(1), version = app.arguments().at(2);
    if (!cache.isValid() || !Update::allowed("//192.168.2.36/发布") || Update::allowed("//other/share") ||
        Update::allowed("//192.168.2.36/share/../test"))
        return 2;
    auto path = Update::latest(source, "0.5.1.0", cache.path());
    if (!QFileInfo::exists(path) || !path.contains("AIOA-V" + version + "-" + Update::channel() + "/"))
        return 3;
    if (!Update::latest(cache.path(), version, cache.path()).isEmpty() ||
        !Update::latest(cache.path(), "10.0.0", cache.path()).isEmpty())
        return 4;
    if (Update::latest(cache.path(), "0.9.9", cache.path()) != path)
        return 5;
    QFile exe(path);
    if (!exe.open(QIODevice::Append) || exe.write("x") != 1)
        return 6;
    exe.close();
    if (!Update::latest(cache.path(), "0.9.9", cache.path()).isEmpty())
        return 7;
    if (Update::latest(source, "0.9.9", cache.path()) != path)
        return 8;
    QFile sig(QFileInfo(path).dir().filePath("update.sig"));
    if (!sig.open(QIODevice::Append) || sig.write("x") != 1)
        return 9;
    sig.close();
    if (!Update::latest(cache.path(), "0.9.9", cache.path()).isEmpty())
        return 10;
    return 0;
}
