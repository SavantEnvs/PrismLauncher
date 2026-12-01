// Game log parser: the launcher feeds every line of Minecraft's stdout (log4j XML events or plain
// text, attacker-influenced via servers/mods) to LogParser::appendLine/parseAvailable, and guesses
// a level for plain lines with LogParser::guessLevel (see tests/XmlLogs_test.cpp).
#include <cstddef>
#include <cstdint>
#include <variant>

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include "MessageLevel.h"
#include "logs/LogParser.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    QString text = QString::fromUtf8(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    LogParser parser;
    MessageLevel level = MessageLevel::Unknown;
    const QStringList lines = text.split(u'\n');
    for (const QString& line : lines) {
        parser.appendLine(line);
        for (const auto& item : parser.parseAvailable()) {
            if (auto* e = std::get_if<LogParser::LogEntry>(&item)) {
                (void)e->timestamp.isValid();
            } else if (auto* p = std::get_if<LogParser::PlainText>(&item)) {
                level = LogParser::guessLevel(p->message, level);
            }
        }
        if (auto err = parser.getError()) (void)err->errMessage.size();
        level = LogParser::guessLevel(line, level);
        QString copy = line;
        (void)MessageLevel::takeFromLine(copy);
        copy = line;
        (void)MessageLevel::takeFromLauncherLine(copy);
    }
    return 0;
}
