// SPDX-License-Identifier: GPL-2.0-or-later
#include "systemlog.h"

#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

#include <chrono>
#include <memory>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
constexpr auto Patience = 10s;
constexpr qsizetype LongestLine = 500;
}

void SystemLog::read(const QStringList &arguments, QObject *context, std::function<void(const QString &)> done)
{
    auto process = new QProcess(context);
    process->setStandardErrorFile(QProcess::nullDevice());
    auto finish = [process, done = std::move(done), ended = std::make_shared<bool>(false)] {
        if (!std::exchange(*ended, true)) {
            process->deleteLater();
            done(QString::fromUtf8(process->readAllStandardOutput()).trimmed());
        }
    };
    QObject::connect(process, &QProcess::finished, context, finish);
    QObject::connect(process, &QProcess::errorOccurred, context, finish);
    QTimer::singleShot(Patience, process, &QProcess::kill);
    process->start(u"journalctl"_s, QStringList{u"--quiet"_s, u"--no-pager"_s, u"--no-hostname"_s} + arguments, QIODevice::ReadOnly);
}

QString SystemLog::condense(const QString &text, int maxLines)
{
    static const QRegularExpression progress(u"\\]: (percentage \\d+%|status [a-z-]+|sent (msg|mode) to plymouth .*)$"_s);
    QStringList lines;
    const QStringList all = text.split(u'\n', Qt::SkipEmptyParts);
    for (const QString &line : all) {
        if (!progress.match(line).hasMatch()) {
            lines.append(line.size() > LongestLine ? line.first(LongestLine) + u'…' : line);
        }
    }
    if (lines.size() > maxLines) {
        lines = QStringList{u"…"_s} + lines.last(maxLines);
    }
    return lines.join(u'\n');
}
