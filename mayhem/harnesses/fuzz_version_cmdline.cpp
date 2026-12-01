// Small string parsers fed by remote metadata and instance config: Version (mod/loader/MC version
// comparison from Modrinth/CurseForge/meta JSON) and Commandline (instance wrapper/pre-launch
// commands). Input: two strings separated by the first NUL byte.
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include "Commandline.h"
#include "Version.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    const char* p = reinterpret_cast<const char*>(data);
    size_t cut = 0;
    while (cut < size && p[cut] != '\0') ++cut;
    QString a = QString::fromUtf8(p, static_cast<qsizetype>(cut));
    QString b = cut < size ? QString::fromUtf8(p + cut + 1, static_cast<qsizetype>(size - cut - 1)) : QString();

    Version va(a), vb(b);
    auto ab = va <=> vb;
    auto ba = vb <=> va;
    (void)ab; (void)ba;
    (void)(va == vb);
    (void)va.toString();

    (void)Commandline::splitArgs(a);
    QProcessEnvironment env;
    env.insert("INST_NAME", b);
    env.insert("INST_DIR", "/tmp/inst");
    (void)Commandline::expandVariables(a, env);
    (void)Commandline::process(a, env);
    (void)Commandline::quoteForSplitCommand(a);
    return 0;
}
