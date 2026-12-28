// SPDX-License-Identifier: GPL-2.0-or-later
#include "packagekitbackend.h"

#include "descriptiontext.h"
#include "failurereport.h"
#include "systemlog.h"

#include <PackageKit/Daemon>
#include <PackageKit/Details>
#include <PackageKit/Offline>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QMetaEnum>
#include <QSet>
#include <QSysInfo>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <iterator>
#include <limits>
#include <memory>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
const QString Service = u"org.freedesktop.PackageKit"_s;
const QString ServicePath = u"/org/freedesktop/PackageKit"_s;
const QString OfflineInterface = u"org.freedesktop.PackageKit.Offline"_s;

// Changes come in bursts. PackageKit announces our own ones too, some of them a
// few seconds late, and looking at those once is enough.
constexpr auto Burst = 3s;
constexpr auto OwnEcho = 10s;

// PackageKit cancels work in the background as soon as any program asks for
// something in the foreground. Discover's notifier, which runs in every Plasma
// session, does that right after each refresh, also after ours. So wait a little
// and try again, as PackageKit's own client library does. The last try is in the
// foreground, where nothing cancels it, and so is all that the user waits for.
constexpr std::chrono::milliseconds Pauses[]{1s, 3s, 10s, 20s};

QSet<QString> asSet(const QStringList &list)
{
    return {list.begin(), list.end()};
}

/// The action's name as in PendingUpdate, or nothing for what is not a change of its own.
QString actionName(PackageKit::Transaction::Info info)
{
    switch (info) {
    case PackageKit::Transaction::InfoUpdating:
        return u"Upgrade"_s;
    case PackageKit::Transaction::InfoInstalling:
        return u"Install"_s;
    case PackageKit::Transaction::InfoObsoleting: // the new package is listed too
    case PackageKit::Transaction::InfoFinished:
        return {};
    case PackageKit::Transaction::InfoRemoving:
        return u"Remove"_s;
    default:
        return u"Other"_s;
    }
}

QString errorName(PackageKit::Transaction::Error error)
{
    return QString::fromLatin1(QMetaEnum::fromType<PackageKit::Transaction::Error>().valueToKey(error));
}

PackageKit::Transaction *refreshAll()
{
    return PackageKit::Daemon::refreshCache(true);
}

/// The dnf5 backend ends its messages with "; ", even if nothing came before that.
QString tidied(QString message)
{
    message = message.trimmed();
    while (message.endsWith(u';') || message.endsWith(u':')) {
        message = message.chopped(1).trimmed();
    }
    if (message == "Transaction failed"_L1) {
        // Seen when a package's own script fails.
        message += u'\n' + PackageKitBackend::tr("PackageKit gave no reason. Often a script inside one of the packages has failed.");
    }
    return message;
}

}

PackageKitBackend::PackageKitBackend(QObject *parent)
    : UpdateBackend(parent)
{
    m_lookAgain.setSingleShot(true);
    connect(&m_lookAgain, &QTimer::timeout, this, &UpdateBackend::changedElsewhere);

    const auto daemon = PackageKit::Daemon::global();
    connect(daemon, &PackageKit::Daemon::updatesChanged, this, &PackageKitBackend::onDaemonChanged);
    connect(daemon->offline(), &PackageKit::Offline::changed, this, &PackageKitBackend::onDaemonChanged);
}

void PackageKitBackend::setAbilities(const SystemAbilities &abilities)
{
    m_abilities = abilities;
}

void PackageKitBackend::onDaemonChanged()
{
    const auto sinceOwn = m_lastOwnWork.isValid() ? std::chrono::duration_cast<std::chrono::milliseconds>(m_lastOwnWork.durationElapsed()) : OwnEcho;
    m_lookAgain.start(std::max<std::chrono::milliseconds>(Burst, OwnEcho - sinceOwn));
}

void PackageKitBackend::fail(const QString &message)
{
    Q_EMIT failed(message);
}

void PackageKitBackend::run(const Create &create, bool interactive, std::function<void()> done)
{
    tryRun(create, interactive, [this, done = std::move(done)](const QString &error) {
        if (error.isEmpty()) {
            done();
        } else {
            fail(error);
        }
    });
}

void PackageKitBackend::tryRun(const Create &create, bool interactive, std::function<void(const QString &error)> done, int attempt)
{
    const auto transaction = create();
    const bool lastTry = attempt == int(std::size(Pauses));
    const bool foreground = interactive || m_userWaits || lastTry;
    m_lastOwnWork.start();
    transaction->setHints(QStringList{u"interactive=%1"_s.arg(interactive ? "true"_L1 : "false"_L1), //
                                      u"background=%1"_s.arg(foreground ? "false"_L1 : "true"_L1)});
    // The end is reported twice if PackageKit crashes.
    struct Progress {
        QString error;
        bool ended = false;
    };
    const auto state = std::make_shared<Progress>();
    connect(transaction, &Transaction::errorCode, this, [this, state](Transaction::Error error, const QString &details) {
        if (state->error.isEmpty()) {
            state->error = tidied(details);
            m_errorCode = errorName(error);
        }
    });
    connect(transaction, &Transaction::finished, this, [this, state, create, interactive, attempt, lastTry, done = std::move(done)](Transaction::Exit exit, uint) {
        if (state->ended) {
            return;
        }
        state->ended = true;
        m_lastOwnWork.start();
        if (exit == Transaction::ExitSuccess) {
            done({});
        } else if (exit == Transaction::ExitCancelledPriority && !lastTry) {
            qInfo("Another program needs PackageKit. Trying again soon.");
            QTimer::singleShot(Pauses[attempt], this, [this, create, interactive, attempt, done] {
                tryRun(create, interactive, done, attempt + 1);
            });
        } else if (exit == Transaction::ExitCancelledPriority) {
            done(tr("Another program was using PackageKit. Please try again later."));
        } else {
            done(state->error.isEmpty() ? tr("PackageKit stopped without saying why.") : state->error);
        }
    });
}

/// Calls directly instead of through PackageKit::Offline, which can show old
/// values and always lets PackageKit ask for a password.
void PackageKitBackend::callOffline(const QString &method, const QVariantList &arguments, bool interactive, std::function<void(const QDBusMessage &)> done)
{
    m_lastOwnWork.start();
    auto message = QDBusMessage::createMethodCall(Service, ServicePath, OfflineInterface, method);
    message.setArguments(arguments);
    message.setInteractiveAuthorizationAllowed(interactive);
    // A password prompt may stay open for long.
    const int timeout = interactive ? std::numeric_limits<int>::max() : -1;
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, done = std::move(done)] {
        watcher->deleteLater();
        done(watcher->reply());
    });
}

void PackageKitBackend::readOffline(std::function<void(const Offline &)> done)
{
    auto message = QDBusMessage::createMethodCall(Service, ServicePath, u"org.freedesktop.DBus.Properties"_s, u"GetAll"_s);
    message << OfflineInterface;
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, done = std::move(done)] {
        watcher->deleteLater();
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        if (reply.isError()) {
            fail(reply.error().message());
            return;
        }
        const QVariantMap values = reply.value();
        QString upgradeTo;
        if (values.value(u"UpgradePrepared"_s).toBool()) {
            upgradeTo = qdbus_cast<QVariantMap>(values.value(u"PreparedUpgrade"_s)).value(u"version"_s, u"?"_s).toString();
        }
        done({
            .prepared = values.value(u"UpdatePrepared"_s).toBool(),
            .triggered = values.value(u"UpdateTriggered"_s).toBool(),
            .upgradeTo = upgradeTo,
            .upgradeTriggered = values.value(u"UpgradeTriggered"_s).toBool(),
        });
    });
}

/// The packages that are downloaded for an offline install; none if it was dropped.
void PackageKitBackend::readPrepared(std::function<void(const QStringList &)> done)
{
    callOffline(u"GetPrepared"_s, {}, false, [done = std::move(done)](const QDBusMessage &reply) {
        done(reply.type() == QDBusMessage::ReplyMessage ? reply.arguments().value(0).toStringList() : QStringList());
    });
}

void PackageKitBackend::queryOfflineStatus()
{
    readOffline([this](const Offline &offline) {
        readPrepared([this, offline](const QStringList &prepared) {
            // Another program may have prepared something else.
            const bool ours = m_wanted.isEmpty() || asSet(prepared) == asSet(m_wanted) || asSet(prepared) == asSet(m_prepared);
            if (offline.prepared && ours) {
                m_prepared = prepared; // maybe before the last login
            }
            // Answers with an error if there is no result.
            callOffline(u"GetResults"_s, {}, false, [this, offline, ours](const QDBusMessage &reply) {
                OfflineStatus status;
                status.staged = offline.prepared && ours;
                status.scheduled = offline.triggered;
                status.upgradeTo = offline.upgradeTo;
                status.upgradeScheduled = offline.upgradeTriggered;
                if (reply.type() == QDBusMessage::ReplyMessage) {
                    const bool success = reply.arguments().value(0).toBool();
                    status.lastInstall = success ? OfflineStatus::Succeeded : OfflineStatus::Failed;
                    status.lastError = tidied(reply.arguments().value(5).toString());
                    m_errorCode = success ? QString() : errorName(Transaction::Error(reply.arguments().value(4).toUInt()));
                }
                Q_EMIT offlineStatus(status);
            });
        });
    });
}

void PackageKitBackend::forgetLastInstall()
{
    callOffline(u"ClearResults"_s, {}, false, [](const QDBusMessage &reply) {
        if (reply.type() == QDBusMessage::ErrorMessage) {
            qWarning("Could not clear the last result: %s", qUtf8Printable(reply.errorMessage()));
        }
    });
}

void PackageKitBackend::failWaitingUpgrade()
{
    fail(tr("An upgrade of the whole system is waiting for a restart. Finish or cancel it first."));
}

/// Whether PackageKit may still be thinking of another version of the system.
///
/// Its dnf5 backend (seen in 1.4.1) keeps looking at the repositories of the new
/// version after it has simulated or downloaded an upgrade, for any program. It
/// then lists the packages of the new version as ordinary updates. Installing
/// some of those would mix two versions. Refreshing brings it back.
void PackageKitBackend::readUpgradeTraces(std::function<void(bool)> done)
{
    if (!m_abilities.systemUpgrade) {
        done(false);
        return;
    }
    auto ask = [this](Transaction::Role role, std::function<void(uint)> answer) {
        auto watcher = new QDBusPendingCallWatcher(PackageKit::Daemon::getTimeSinceAction(role), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, answer = std::move(answer)] {
            watcher->deleteLater();
            const QDBusPendingReply<uint> reply = *watcher;
            answer(reply.isError() ? std::numeric_limits<uint>::max() : reply.value()); // the highest value means never
        });
    };
    ask(Transaction::RoleUpgradeSystem, [ask, done = std::move(done)](uint upgrade) {
        ask(Transaction::RoleRefreshCache, [upgrade, done](uint refresh) {
            done(upgrade < refresh);
        });
    });
}

void PackageKitBackend::findUpdates(std::function<void(const QStringList &)> done)
{
    struct Found {
        QStringList all;
        QSet<QString> security;
    };
    const auto found = std::make_shared<Found>();
    auto create = [this, found] {
        *found = {};
        const auto transaction = PackageKit::Daemon::getUpdates();
        connect(transaction, &Transaction::package, this, [found](Transaction::Info info, const QString &id) {
            if (info != Transaction::InfoBlocked) {
                found->all.append(id);
            }
            if (info == Transaction::InfoSecurity) {
                found->security.insert(id);
            }
        });
        return transaction;
    };
    run(create, false, [this, found, done = std::move(done)] {
        m_security = found->security;
        done(found->all);
    });
}

/// Finds out everything that installing m_wanted would change.
void PackageKitBackend::describe(std::function<void(const QList<PendingUpdate> &)> done)
{
    struct Found {
        QList<PendingUpdate> updates;
        QStringList ids; // in the same order
    };
    const auto found = std::make_shared<Found>();
    auto create = [this, found] {
        *found = {};
        const auto simulation = PackageKit::Daemon::updatePackages(m_wanted, Transaction::TransactionFlagOnlyTrusted | Transaction::TransactionFlagSimulate);
        connect(simulation, &Transaction::package, this, [this, found](Transaction::Info info, const QString &id) {
            const QString action = actionName(info);
            if (action.isEmpty() || found->ids.contains(id)) {
                return;
            }
            found->ids.append(id);
            found->updates.append({
                .name = Transaction::packageName(id),
                .version = Transaction::packageVersion(id),
                .arch = Transaction::packageArch(id),
                .repository = Transaction::packageData(id),
                .action = action,
                .security = m_security.contains(id),
            });
        });
        return simulation;
    };
    run(create, false, [this, found, done = std::move(done)] {
        addDescriptions(found->ids, found->updates, [done](QList<PendingUpdate> updates) {
            std::ranges::sort(updates, {}, &PendingUpdate::name);
            done(updates);
        });
    });
}

/// `ids` and `updates` are in the same order. Updates that nothing is known about stay as they are.
void PackageKitBackend::addDescriptions(const QStringList &ids, const QList<PendingUpdate> &updates, std::function<void(const QList<PendingUpdate> &)> done)
{
    if (!m_abilities.descriptions) {
        done(updates);
        return;
    }
    const auto described = std::make_shared<QList<PendingUpdate>>(updates);
    auto create = [this, ids, described] {
        const auto transaction = PackageKit::Daemon::getDetails(ids);
        connect(transaction, &Transaction::details, this, [ids, described](const PackageKit::Details &details) {
            const qsizetype index = ids.indexOf(details.packageId());
            if (index >= 0) {
                const QString text = DescriptionText::reflow(details.description());
                (*described)[index].description = text.isEmpty() ? details.summary() : text;
            }
        });
        return transaction;
    };
    tryRun(create, false, [described, done = std::move(done)](const QString &error) {
        if (!error.isEmpty()) {
            // Not worth giving up the updates for.
            qWarning("Could not get the descriptions: %s", qUtf8Printable(error));
        }
        done(*described);
    });
}

void PackageKitBackend::check(bool refresh, bool mayCancel, bool byUser)
{
    m_userWaits = byUser;
    readOffline([this, refresh, mayCancel](const Offline &offline) {
        if (!offline.upgradeTo.isEmpty()) {
            failWaitingUpgrade(); // prepared by another program just now
            return;
        }
        readPrepared([this, refresh, mayCancel, offline](const QStringList &before) {
            auto look = [this, before] {
                findUpdates([this, before](const QStringList &ids) {
                    m_wanted = ids;
                    if (ids.isEmpty()) {
                        Q_EMIT checked({}, Prepared::Nothing);
                        return;
                    }
                    describe([this, before](const QList<PendingUpdate> &updates) {
                        readPrepared([this, before, updates](const QStringList &now) {
                            const QSet<QString> wanted = asSet(m_wanted);
                            if (asSet(now) == wanted) {
                                m_prepared = now;
                                Q_EMIT checked(updates, Prepared::These);
                                return;
                            }
                            if (asSet(before) != wanted) {
                                const bool earlier = !now.isEmpty() && asSet(now) == asSet(m_prepared);
                                Q_EMIT checked(updates, earlier ? Prepared::Earlier : Prepared::Nothing);
                                return;
                            }
                            // Refreshing made PackageKit forget what it had prepared. The
                            // same packages are still on the disk, so this takes a moment.
                            download(false, [this, updates] {
                                m_prepared = m_wanted;
                                Q_EMIT checked(updates, Prepared::These);
                            });
                        });
                    });
                });
            };
            readUpgradeTraces([this, refresh, mayCancel, offline, look](bool confused) {
                // Refreshing cancels a scheduled install. What is known has to do until then.
                const bool mayRefresh = m_abilities.refresh && (!offline.triggered || mayCancel);
                if (confused && !mayRefresh) {
                    fail(tr("Another program has looked at a new version of the system, and PackageKit is still confused by that. It will be fine after a restart."));
                } else if (mayRefresh && (refresh || confused)) {
                    run(refreshAll, false, [this, look] {
                        Q_EMIT refreshed();
                        look();
                    });
                } else {
                    look();
                }
            });
        });
    });
}

/// PackageKit skips packages that are gone, and installs *all* updates if none
/// is left. So make sure that it still knows the ones that the user saw.
void PackageKitBackend::confirmWanted(std::function<void()> done)
{
    findUpdates([this, done = std::move(done)](const QStringList &ids) {
        if (m_wanted.isEmpty() || !asSet(ids).contains(asSet(m_wanted))) {
            fail(tr("The updates have changed. Please check again."));
            return;
        }
        done();
    });
}

void PackageKitBackend::download(bool interactive, std::function<void()> done)
{
    auto create = [this] {
        const auto transaction = PackageKit::Daemon::updatePackages(m_wanted, Transaction::TransactionFlagOnlyTrusted | Transaction::TransactionFlagOnlyDownload);
        connect(transaction, &Transaction::percentageChanged, this, [this, transaction] {
            if (transaction->status() == Transaction::StatusDownload && transaction->percentage() <= 100) {
                Q_EMIT progress(int(transaction->percentage()));
            }
        });
        return transaction;
    };
    run(create, interactive, std::move(done));
}

void PackageKitBackend::stage(bool interactive)
{
    m_userWaits = interactive;
    confirmWanted([this, interactive] {
        download(interactive, [this] {
            m_prepared = m_wanted;
            Q_EMIT staged();
        });
    });
}

void PackageKitBackend::schedule(AfterInstall after, bool interactive)
{
    readOffline([this, after, interactive](const Offline &offline) {
        if (!offline.upgradeTo.isEmpty()) {
            failWaitingUpgrade();
            return;
        }
        const QString action = after == AfterInstall::PowerOff ? u"power-off"_s : u"reboot"_s;
        callOffline(u"Trigger"_s, {action}, interactive, [this](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage) {
                fail(reply.errorMessage());
                return;
            }
            Q_EMIT scheduled();
        });
    });
}

void PackageKitBackend::unschedule(bool interactive)
{
    callOffline(u"Cancel"_s, {}, interactive, [this](const QDBusMessage &reply) {
        if (reply.type() == QDBusMessage::ErrorMessage) {
            fail(reply.errorMessage());
            return;
        }
        Q_EMIT unscheduled();
    });
}

void PackageKitBackend::prepareUpgrade(const QString &version)
{
    if (!m_abilities.upgradeNeedsSimulation) {
        downloadUpgrade(version);
        return;
    }
    auto simulate = [version] {
        return PackageKit::Daemon::upgradeSystem(version, Transaction::UpgradeKindDefault, Transaction::TransactionFlagOnlyTrusted | Transaction::TransactionFlagSimulate);
    };
    tryRun(simulate, true, [this, version](const QString &error) {
        if (error.isEmpty()) {
            downloadUpgrade(version);
            return;
        }
        tryRun(refreshAll, false, [this, error, code = m_errorCode](const QString &) {
            m_errorCode = code;
            fail(error);
        });
    });
}

void PackageKitBackend::downloadUpgrade(const QString &version)
{
    const auto changes = std::make_shared<QHash<QString, PendingUpdate>>();
    auto create = [this, changes, version] {
        changes->clear();
        const auto transaction = PackageKit::Daemon::upgradeSystem(version, Transaction::UpgradeKindDefault, Transaction::TransactionFlagOnlyTrusted | Transaction::TransactionFlagOnlyDownload);
        connect(transaction, &Transaction::package, this, [changes](Transaction::Info info, const QString &id) {
            const QString action = actionName(info);
            // It also announces each download.
            if (!action.isEmpty() && action != "Other"_L1) {
                changes->insert(id, {.name = Transaction::packageName(id), .version = Transaction::packageVersion(id), .arch = Transaction::packageArch(id), .repository = Transaction::packageData(id), .action = action});
            }
        });
        connect(transaction, &Transaction::percentageChanged, this, [this, transaction] {
            if (transaction->status() == Transaction::StatusDownload && transaction->percentage() <= 100) {
                Q_EMIT progress(int(transaction->percentage()));
            }
        });
        return transaction;
    };
    tryRun(create, true, [this, changes, version](const QString &result) {
        QString error = result;
        if (error.isEmpty() && changes->isEmpty()) {
            // Seen when the repositories do not have that version (yet). DNF skips them.
            error = tr("The repositories have no packages for version %1.").arg(version);
        }
        if (error.isEmpty()) {
            QList<PendingUpdate> list = changes->values();
            std::ranges::sort(list, {}, &PendingUpdate::name);
            Q_EMIT upgradePrepared(list);
            return;
        }
        // See readUpgradeTraces().
        tryRun(refreshAll, false, [this, error, code = m_errorCode](const QString &) {
            m_errorCode = code;
            fail(error);
        });
    });
}

void PackageKitBackend::scheduleUpgrade()
{
    callOffline(u"TriggerUpgrade"_s, {u"reboot"_s}, true, [this](const QDBusMessage &reply) {
        if (reply.type() == QDBusMessage::ErrorMessage) {
            fail(reply.errorMessage());
            return;
        }
        Q_EMIT scheduled();
    });
}

void PackageKitBackend::cancelUpgrade(bool interactive)
{
    // Refreshing throws the prepared upgrade away, and its schedule as well.
    // But without a network it may fail, so the schedule goes first.
    auto forget = [this] {
        run(refreshAll, false, [this] {
            Q_EMIT upgradeCancelled();
        });
    };
    readOffline([this, interactive, forget](const Offline &offline) {
        if (!offline.upgradeTriggered) {
            forget();
            return;
        }
        callOffline(u"Cancel"_s, {}, interactive, [this, forget](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage) {
                fail(reply.errorMessage());
                return;
            }
            forget();
        });
    });
}

void PackageKitBackend::findRepositories()
{
    const auto names = std::make_shared<QStringList>();
    auto create = [this, names] {
        names->clear();
        const auto transaction = PackageKit::Daemon::getRepoList();
        connect(transaction, &Transaction::repoDetail, this, [names](const QString &id, const QString &description, bool enabled) {
            if (enabled) {
                names->append(description.isEmpty() ? id : description);
            }
        });
        return transaction;
    };
    tryRun(create, false, [this, names](const QString &error) {
        if (error.isEmpty()) {
            names->sort(Qt::CaseInsensitive);
            Q_EMIT repositories(*names);
        }
    });
}

/// Asks for all installed versions of these packages.
void PackageKitBackend::readInstalled(const QStringList &names, std::function<void(bool, const QHash<QString, QStringList> &)> done)
{
    if (names.isEmpty() || !m_abilities.installedVersions) {
        done(false, {});
        return;
    }
    const auto versions = std::make_shared<QHash<QString, QStringList>>();
    auto create = [this, names, versions] {
        versions->clear();
        const auto transaction = PackageKit::Daemon::resolve(names, Transaction::FilterInstalled);
        connect(transaction, &Transaction::package, this, [versions](Transaction::Info, const QString &id) {
            (*versions)[Transaction::packageName(id) + u'.' + Transaction::packageArch(id)].append(Transaction::packageVersion(id));
        });
        return transaction;
    };
    tryRun(create, false, [versions, done = std::move(done)](const QString &error) {
        // Finding nothing at all may count as an error.
        done(error.isEmpty(), *versions);
    });
}

void PackageKitBackend::readLogs(const FailureContext &context, std::function<void(const QString &, const QString &, const QString &)> done)
{
    const QStringList units{u"--unit=packagekit.service"_s, u"--unit=packagekit-offline-update.service"_s};
    auto readBoth = [this, units, done = std::move(done)](const QStringList &when) {
        const QStringList about = units + when;
        SystemLog::read(about, this, [this, about, when, done](const QString &log) {
            SystemLog::read(QStringList{u"--priority=err"_s} + when, this, [about, log, done](const QString &errors) {
                done(SystemLog::condense(log, 200), "sudo journalctl "_L1 + about.join(u' '), SystemLog::condense(errors, 40));
            });
        });
    };
    if (context.task != FailureContext::InstallDuringRestart && context.task != FailureContext::UpgradeDuringRestart) {
        readBoth({"--since=@"_L1 + QString::number(context.since.toSecsSinceEpoch())});
        return;
    }
    // The computer has been restarted since, maybe more than once. Take the
    // start in which PackageKit's service for this has last written something.
    SystemLog::read({units.last(), u"--lines=1"_s, u"--output=cat"_s, u"--output-fields=_BOOT_ID"_s}, this, [readBoth](const QString &boot) {
        readBoth({boot.isEmpty() ? u"--boot=-1"_s : "--boot="_L1 + boot});
    });
}

void PackageKitBackend::investigate(const FailureContext &context)
{
    QStringList names;
    for (const PendingUpdate &update : context.attempted) {
        names.append(update.name);
    }
    names.removeDuplicates();
    readInstalled(names, [this, context, errorCode = m_errorCode](bool known, const QHash<QString, QStringList> &versions) {
        FailureFacts facts;
        facts.errorCode = errorCode;
        facts.installedKnown = known;
        facts.installed = versions;
        const auto daemon = PackageKit::Daemon::global();
        facts.packageManager = u"PackageKit %1.%2.%3 (%4)"_s.arg(daemon->versionMajor()).arg(daemon->versionMinor()).arg(daemon->versionMicro()).arg(daemon->backendName());
        if (daemon->backendName().startsWith("dnf"_L1)) {
            // PackageKit does not pass on what the scripts of packages and the mirrors say.
            if (context.task == FailureContext::Check) {
                facts.command = u"sudo dnf check-upgrade --refresh"_s;
            } else if (context.task == FailureContext::Download) {
                facts.command = u"sudo dnf upgrade --downloadonly"_s;
            } else if (context.task == FailureContext::DownloadUpgrade || context.task == FailureContext::UpgradeDuringRestart) {
                facts.command = QSysInfo::productVersion() == context.version
                    ? u"sudo dnf distro-sync"_s // it got far enough to finish without another restart
                    : "sudo dnf system-upgrade download --releasever="_L1 + context.version + "\n  sudo dnf offline reboot"_L1;
            } else if (const auto missing = FailureReport::outcome(context.attempted, facts).missing; !missing.isEmpty()) {
                QStringList upgrade;
                for (const PendingUpdate &update : missing) {
                    if (update.action != "Remove"_L1 && !upgrade.contains(update.name)) {
                        upgrade.append(update.name);
                    }
                }
                facts.command = "sudo dnf upgrade "_L1 + upgrade.join(u' ');
            }
        }
        readLogs(context, [this, facts](const QString &log, const QString &command, const QString &otherErrors) {
            FailureFacts all = facts;
            all.log = log;
            all.logCommand = command;
            all.otherErrors = otherErrors;
            Q_EMIT investigated(all);
        });
    });
}
