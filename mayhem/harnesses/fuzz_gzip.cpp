// GZip wrapper (zlib inflate) used for level.dat and .log.gz files (OtherLogsPage): GZip::unzip on
// the raw bytes, and GZip::readGzFileByBlocks on the same bytes staged as a temp .gz file with a
// line-splitting block handler, as OtherLogsPage reads compressed logs.
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include "GZip.h"

static QTemporaryDir* g_dir;

extern "C" int LLVMFuzzerInitialize(int*, char***) {
    const char* t = getenv("TMPDIR");
    g_dir = new QTemporaryDir(QString::fromLocal8Bit(t && *t ? t : "/tmp") + "/fuzz_gzip-XXXXXX");
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    QByteArray in(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    QByteArray out;
    if (GZip::unzip(in, out)) {
        QByteArray again, round;
        if (GZip::zip(out, again) && GZip::unzip(again, round) && round != out) abort();
    }
    if (!g_dir || !g_dir->isValid()) return 0;
    QFile f(g_dir->filePath("input.log.gz"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 0;
    f.write(in);
    f.close();
    QByteArray pending;
    qsizetype lines = 0;
    (void)GZip::readGzFileByBlocks(&f, [&](const QByteArray& block) {
        pending += block;
        qsizetype nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            ++lines;
            pending.remove(0, nl + 1);
        }
        return true;
    });
    f.close();
    return 0;
}
