// Mod-jar metadata readers: when the launcher indexes a mod (ModUtils::processZIP/processLitemod in
// launcher/minecraft/mod/tasks/LocalModParseTask.cpp) it reads one metadata file out of the
// downloaded jar and hands its raw bytes to one of these readers. The first input byte picks the
// reader (the file processZIP would have dispatched on); the rest is that file's contents.
//
// Only the readers that do not go through Json::requireDocument are fuzzed here (toml++, INIFile,
// qdcss). The JSON readers (ReadMCModInfo, ReadQuiltModInfo, ReadFabricModInfo, ReadLiteModInfo) are
// left out: Json.cpp's isBinaryJson memcmps 4 bytes of any input, so every 2-4 byte input is an ASan
// heap-buffer-overflow. libFuzzer reaches one by its 4th iteration from an empty corpus, and Mayhem's
// startup check ("failed to fuzz for 5 iterations") then fails the whole run.
#include <cstddef>
#include <cstdint>

#include <QByteArray>
#include <QString>

#include "minecraft/mod/ModDetails.h"
#include "minecraft/mod/tasks/LocalModParseTask.h"

namespace ModUtils {
// Defined (non-static) in LocalModParseTask.cpp but not declared in its header.
ModDetails ReadMCModTOML(const QByteArray& contents);
ModDetails ReadNilModInfo(const QByteArray& contents, QString fname);
}  // namespace ModUtils

static void touch(const ModDetails& d) {
    volatile qsizetype n = d.mod_id.size() + d.name.size() + d.version.size() + d.mcversion.size() +
                           d.homeurl.size() + d.description.size() + d.authors.size() + d.icon_file.size();
    (void)n;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size < 1) return -1;
    const QByteArray contents(reinterpret_cast<const char*>(data + 1), static_cast<qsizetype>(size - 1));
    switch (data[0] % 3) {
        case 0: touch(ModUtils::ReadMCModTOML(contents)); break;       // META-INF/[neoforge.]mods.toml
        case 1: touch(ModUtils::ReadForgeInfo(contents)); break;       // forgeversion.properties
        case 2: touch(ModUtils::ReadNilModInfo(contents, QStringLiteral("example.nilmod.css"))); break;
    }
    return 0;
}
