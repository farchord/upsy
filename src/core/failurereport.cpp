// SPDX-License-Identifier: GPL-2.0-or-later
#include "failurereport.h"

#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QSysInfo>

using namespace Qt::StringLiterals;

namespace
{
QString shortVersion(const QString &version)
{
    return version.startsWith("0:"_L1) ? version.mid(2) : version;
}

QString key(const PendingUpdate &update)
{
    return update.name + u'.' + update.arch;
}
}

FailureReport::Outcome FailureReport::outcome(const QList<PendingUpdate> &attempted, const FailureFacts &facts)
{
    Outcome result;
    if (!facts.installedKnown) {
        return result;
    }
    for (const PendingUpdate &update : attempted) {
        const bool present = facts.installed.value(key(update)).contains(update.version);
        const bool done = update.action == "Remove"_L1 ? !present : present;
        (done ? result.done : result.missing).append(update);
    }
    return result;
}

QStringList FailureReport::failedScripts(const QString &log)
{
    static const QRegularExpression line(u"rpm\\[\\d+\\]: scriptlet (%\\w+)\\(([^)]+)\\) failure"_s);
    QStringList scripts;
    for (const QRegularExpressionMatch &match : line.globalMatch(log)) {
        const QString script = match.captured(2) + " ("_L1 + match.captured(1) + u')';
        if (!scripts.contains(script)) {
            scripts.append(script);
        }
    }
    return scripts;
}

QString FailureReport::summary(const FailureContext &context, const FailureFacts &facts)
{
    QStringList sentences;
    const QStringList scripts = failedScripts(facts.log);
    if (!scripts.isEmpty()) {
        sentences.append(tr("According to the system log, a script of this package failed: %1.").arg(scripts.join(u", "_s)));
    }
    const Outcome result = outcome(context.attempted, facts);
    if (result.done.isEmpty() && result.missing.isEmpty()) {
        return sentences.join(u' ');
    }
    if (result.missing.isEmpty()) {
        sentences.append(tr("All packages were installed, but at least one of them reported a problem."));
    } else if (result.done.isEmpty()) {
        sentences.append(tr("Nothing was installed."));
    } else {
        QStringList names;
        for (const PendingUpdate &update : result.missing.first(std::min<qsizetype>(result.missing.size(), 5))) {
            names.append(update.name);
        }
        if (names.size() < result.missing.size()) {
            names.append(u"…"_s);
        }
        sentences.append(tr("Not installed: %1. The other packages were installed.").arg(names.join(u", "_s)));
    }
    return sentences.join(u' ');
}

QString FailureReport::text(const QString &message, const FailureContext &context, const FailureFacts &facts)
{
    QString doing;
    switch (context.task) {
    case FailureContext::Check:
        doing = tr("Checking for updates");
        break;
    case FailureContext::Download:
        doing = tr("Downloading updates");
        break;
    case FailureContext::Install:
        doing = tr("Installing updates while the computer was running");
        break;
    case FailureContext::InstallDuringRestart:
        doing = tr("Installing updates during a restart");
        break;
    case FailureContext::Schedule:
        doing = tr("Changing what the next restart does");
        break;
    case FailureContext::DownloadUpgrade:
        doing = tr("Downloading version %1 of the system").arg(context.version);
        break;
    case FailureContext::UpgradeDuringRestart:
        doing = tr("Upgrading the system to version %1 during a restart").arg(context.version);
        break;
    }

    QStringList parts;
    QStringList head{
        tr("What failed: %1").arg(doing),
        tr("Reported: %1").arg(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat)),
        tr("System: %1").arg(QSysInfo::prettyProductName() + ", "_L1 + QSysInfo::kernelType() + u' ' + QSysInfo::kernelVersion()),
        tr("Program: %1").arg(QString(QCoreApplication::applicationName() + u' ' + QCoreApplication::applicationVersion()).trimmed()),
    };
    if (!facts.packageManager.isEmpty()) {
        head.append(tr("Package manager: %1").arg(facts.packageManager));
    }
    parts.append(head.join(u'\n'));

    QString reason = tr("Error message:") + u'\n' + message;
    if (!facts.errorCode.isEmpty()) {
        reason += "\n("_L1 + facts.errorCode + u')';
    }
    const QStringList scripts = failedScripts(facts.log);
    if (!scripts.isEmpty()) {
        reason += u"\n\n"_s + tr("Failed scripts of packages:") + "\n  "_L1 + scripts.join("\n  "_L1);
    }
    parts.append(reason);

    auto list = [&parts](const QString &title, const QList<PendingUpdate> &updates, auto line) {
        if (updates.isEmpty()) {
            return;
        }
        QStringList lines{title};
        for (const PendingUpdate &update : updates) {
            lines.append(u"  "_s + line(update));
        }
        parts.append(lines.join(u'\n'));
    };
    auto plain = [](const PendingUpdate &update) {
        return key(update) + u' ' + shortVersion(update.version);
    };
    const Outcome result = outcome(context.attempted, facts);
    list(tr("Not installed (%1):").arg(result.missing.size()), result.missing, [&](const PendingUpdate &update) {
        const QString current = facts.installed.value(key(update)).join(u", "_s);
        if (update.action == "Remove"_L1) {
            return tr("%1, which should have been removed").arg(plain(update));
        }
        return current.isEmpty() ? plain(update) : tr("%1, still at %2").arg(plain(update), shortVersion(current));
    });
    list(tr("Installed (%1):").arg(result.done.size()), result.done, plain);
    if (!context.attempted.isEmpty() && !facts.installedKnown) {
        list(tr("Updates (%1), some of which may be installed:").arg(context.attempted.size()), context.attempted, plain);
    }

    if (!facts.command.isEmpty()) {
        parts.append(tr("This command tries again in a terminal, and shows messages that are missing here:") + u'\n' + "  "_L1 + facts.command);
    }
    if (facts.log.isEmpty()) {
        parts.append(tr("The system log says nothing about this, or this user may not read it. An administrator can look with this command:") + u'\n' + "  "_L1
                     + facts.logCommand);
    } else {
        parts.append(tr("From the system log:") + u'\n' + facts.log);
    }
    if (!facts.otherErrors.isEmpty()) {
        parts.append(tr("Other errors in the system log at that time, which may have nothing to do with it:") + u'\n' + facts.otherErrors);
    }
    return parts.join(u"\n\n"_s);
}
