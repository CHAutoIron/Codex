#pragma once
#include <QtCore>
#include <zlib.h>

// Read only caller-selected entries in memory. Never use an archive-provided path as an output name.
class ZipArchive {
    const QByteArray &bytes;
    QHash<QString, qsizetype> entries;
    quint64 budget = 64 * 1024 * 1024;
    static void require(bool ok) {
        if (!ok)
            throw QString("XLSX 文件损坏、加密或格式不受支持，请重新导出。");
    }
    template <class T> T number(qsizetype pos) const {
        require(pos >= 0 && pos + qsizetype(sizeof(T)) <= bytes.size());
        return qFromLittleEndian<T>(bytes.constData() + pos);
    }

  public:
    explicit ZipArchive(const QByteArray &b) : bytes(b) {
        auto end = b.lastIndexOf("PK\x05\x06");
        if (end < 0)
            throw QString("XLSX 文件不完整，找不到压缩包的结束标记。请检查本地文件是否完整。");
        require(end >= 0 && end + 22 + number<quint16>(end + 20) == b.size());
        qsizetype p = number<quint32>(end + 16);
        int count = number<quint16>(end + 10);
        require(count <= 4096);
        for (int i = 0; i < count; ++i) {
            require(p + 46 <= end && number<quint32>(p) == 0x02014b50);
            auto len = number<quint16>(p + 28);
            auto next = p + 46 + len + number<quint16>(p + 30) + number<quint16>(p + 32);
            require(next <= end);
            entries.insert(QString::fromUtf8(bytes.constData() + p + 46, len), p);
            p = next;
        }
    }
    bool contains(const QString &path) const {
        return entries.contains(path);
    }
    QByteArray part(QString path, bool optional = false) {
        if (!entries.contains(path) && optional)
            return {};
        auto p = entries.value(path, -1);
        require(p >= 0 && !(number<quint16>(p + 8) & 1));
        auto method = number<quint16>(p + 10);
        auto packed = number<quint32>(p + 20), size = number<quint32>(p + 24);
        qsizetype start = number<quint32>(p + 42);
        require(number<quint32>(start) == 0x04034b50);
        start += 30 + number<quint16>(start + 26) + number<quint16>(start + 28);
        require(size <= budget && start + packed <= bytes.size());
        budget -= size;
        QByteArray out;
        if (method == 0) {
            require(packed == size);
            out = bytes.mid(start, size);
        } else {
            require(method == 8);
            out.resize(size);
            z_stream stream{};
            stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(bytes.constData() + start));
            stream.avail_in = packed;
            stream.next_out = reinterpret_cast<Bytef *>(out.data());
            stream.avail_out = size;
            require(inflateInit2(&stream, -MAX_WBITS) == Z_OK);
            auto code = inflate(&stream, Z_FINISH);
            inflateEnd(&stream);
            require(code == Z_STREAM_END && stream.total_out == size);
        }
        require(crc32(0, reinterpret_cast<const Bytef *>(out.constData()), size) == number<quint32>(p + 16));
        return out;
    }
};
