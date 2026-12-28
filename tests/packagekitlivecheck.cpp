// SPDX-License-Identifier: GPL-2.0-or-later
//
// Usage: packagekitlivecheck status|check|stage|poweroff|reboot|unschedule|watch|explain|abilities
//        packagekitlivecheck upgrade <version>, or upgrade-reboot|upgrade-cancel|repositories
// Runs one operation of PackageKitBackend, after a check if it needs one, and
// prints every signal it sends. "watch" waits for changes by other programs.
// "explain" reports on an install that failed during the last restart.
#include "failurereport.h"
#include "packagekitbackend.h"
#include "systemabilities.h"

#include <QCoreApplication>
#include <QTextStream>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString operation = app.arguments().value(1);
    QTextStream out(stdout);
    PackageKitBackend backend;
    SystemAbilities abilities;
    abilities.systemUpgrade = true;
    backend.setAbilities(abilities);
    QList<PendingUpdate> found;
    QString message;
    FailureContext context{.task = FailureContext::Check, .since = QDateTime::currentDateTime()};

    auto finish = [&](const QString &text, int code = 0) {
        out << text << Qt::endl;
        QCoreApplication::exit(code);
    };
    QObject::connect(&backend, &UpdateBackend::offlineStatus, &app, [&](const OfflineStatus &s) {
        if (operation == "explain"_L1 && s.lastInstall == OfflineStatus::Failed) {
            message = s.lastError;
            context.task = FailureContext::InstallDuringRestart;
            context.attempted = found;
            backend.investigate(context);
            return;
        }
        finish(u"status staged=%1 scheduled=%2 last=%3 %4 upgrade=%5 scheduled=%6"_s.arg(s.staged).arg(s.scheduled).arg(s.lastInstall).arg(s.lastError, s.upgradeTo).arg(s.upgradeScheduled));
    });
    QObject::connect(&backend, &UpdateBackend::checked, &app, [&](const QList<PendingUpdate> &updates, UpdateBackend::Prepared prepared) {
        found = updates;
        for (const PendingUpdate &u : updates) {
            out << "  " << u.action << ' ' << u.name << ' ' << u.version << ' ' << u.repository << (u.security ? " security" : "") << " \"" << u.description << '"' << Qt::endl;
        }
        out << "checked " << updates.size() << " staged=" << (prepared == UpdateBackend::Prepared::These) << Qt::endl;
        if (operation == "stage"_L1) {
            backend.stage(false);
        } else if (operation == "explain"_L1) {
            backend.queryOfflineStatus();
        } else {
            QCoreApplication::exit(0);
        }
    });
    QObject::connect(&backend, &UpdateBackend::staged, &app, [&] {
        finish(u"staged"_s);
    });
    QObject::connect(&backend, &UpdateBackend::scheduled, &app, [&] {
        finish(u"scheduled"_s);
    });
    QObject::connect(&backend, &UpdateBackend::unscheduled, &app, [&] {
        finish(u"unscheduled"_s);
    });
    QObject::connect(&backend, &UpdateBackend::upgradePrepared, &app, [&](const QList<PendingUpdate> &changes) {
        for (const PendingUpdate &u : changes) {
            out << "  " << u.action << ' ' << u.name << ' ' << u.version << Qt::endl;
        }
        finish(u"upgrade prepared"_s);
    });
    QObject::connect(&backend, &UpdateBackend::upgradeCancelled, &app, [&] {
        finish(u"upgrade cancelled"_s);
    });
    QObject::connect(&backend, &UpdateBackend::repositories, &app, [&](const QStringList &names) {
        finish(u"repositories: "_s + names.join(u" | "_s));
    });
    QObject::connect(&backend, &UpdateBackend::changedElsewhere, &app, [&] {
        out << "changed elsewhere" << Qt::endl;
    });
    QObject::connect(&backend, &UpdateBackend::progress, &app, [&](int percent) {
        out << "progress " << percent << Qt::endl;
    });
    QObject::connect(&backend, &UpdateBackend::failed, &app, [&](const QString &text) {
        out << "FAILED " << text << Qt::endl;
        message = text;
        if (operation == "stage"_L1) {
            context.task = FailureContext::Download;
        } else if (operation == "upgrade"_L1) {
            context.task = FailureContext::DownloadUpgrade;
            context.version = app.arguments().value(2);
        }
        backend.investigate(context);
    });
    QObject::connect(&backend, &UpdateBackend::investigated, &app, [&](const FailureFacts &facts) {
        finish(FailureReport::summary(context, facts) + u'\n' + FailureReport::text(message, context, facts), 1);
    });

    QMetaObject::invokeMethod(
        &app,
        [&] {
            if (operation == "status"_L1) {
                backend.queryOfflineStatus();
            } else if (operation == "check"_L1) {
                backend.check(true, false, app.arguments().value(2) == "user"_L1);
            } else if (operation == "stage"_L1 || operation == "explain"_L1) {
                backend.check(false);
            } else if (operation == "poweroff"_L1) {
                backend.schedule(UpdateBackend::AfterInstall::PowerOff, false);
            } else if (operation == "reboot"_L1) {
                backend.schedule(UpdateBackend::AfterInstall::Restart, false);
            } else if (operation == "unschedule"_L1) {
                backend.unschedule(false);
            } else if (operation == "abilities"_L1) {
                auto reader = new AbilitiesReader(&app);
                QObject::connect(reader, &AbilitiesReader::finished, &app, [&](const SystemAbilities &a) {
                    finish(u"backend=%1 problem=%2 duringRestart=%3 singleRestart=%4 upgrade=%5"_s
                               .arg(a.backend).arg(int(a.problem)).arg(a.installDuringRestart).arg(a.singleRestart).arg(a.systemUpgrade));
                });
                reader->read();
            } else if (operation == "upgrade"_L1) {
                backend.prepareUpgrade(app.arguments().value(2));
            } else if (operation == "upgrade-reboot"_L1) {
                backend.scheduleUpgrade();
            } else if (operation == "upgrade-cancel"_L1) {
                backend.cancelUpgrade(true);
            } else if (operation == "repositories"_L1) {
                backend.findRepositories();
            } else if (operation == "watch"_L1) {
                out << "watching" << Qt::endl;
            } else {
                finish(u"unknown operation"_s, 2);
            }
        },
        Qt::QueuedConnection);
    return app.exec();
}
