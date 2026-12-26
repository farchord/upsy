// SPDX-License-Identifier: GPL-2.0-or-later
#include "demo.h"

#include <KLocalizedString>

#include <QFile>

using namespace Qt::StringLiterals;

namespace
{
QList<PendingUpdate> systemUpdates()
{
    return {
        {u"firefox"_s, u"0:146.0-1.fc45"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, {}, u"Mozilla Firefox is an open-source web browser, designed for standards compliance, performance and portability."_s},
        {u"kernel-core"_s, u"0:7.2.9-300.fc45"_s, u"x86_64"_s, u"updates"_s, u"Install"_s, {}, u"The kernel package contains the Linux kernel (vmlinuz), the core of any Linux operating system. The kernel handles the basic functions of the operating system: memory allocation, process allocation, device input and output, etc."_s},
        {u"plasma-workspace"_s, u"0:6.7.5-1.fc45"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, {}, u"Plasma 6 libraries and runtime components"_s},
        {u"vim-minimal"_s, u"2:9.2.100-1.fc45"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, {}, u"VIM (VIsual editor iMproved) is an updated and improved version of the vi editor.\n\nThis package includes a minimal version, called vi, for when only the base system is available."_s},
    };
}

/// The Smart mode installs these, but they need a new login.
QList<PendingUpdate> sessionUpdates()
{
    return {{u"ibus"_s, u"1.5.34-1.fc45"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, PendingUpdate::Restart::Session, {}}, systemUpdates().last()};
}

/// All but one of the system updates were installed.
FailureFacts failure()
{
    FailureFacts facts;
    facts.packageManager = u"PackageKit 1.4.1 (dnf5)"_s;
    facts.errorCode = u"ErrorTransactionError"_s;
    facts.installedKnown = true;
    const auto updates = systemUpdates();
    for (const PendingUpdate &update : updates) {
        facts.installed.insert(update.name + u'.' + update.arch, {update.version});
    }
    facts.installed[u"vim-minimal.x86_64"_s] = QStringList{u"2:9.2.050-1.fc45"_s};
    facts.command = u"sudo dnf upgrade vim-minimal"_s;
    facts.log = u"Dec 24 09:00:03 pk-offline-update[612]: package updating\tvim-minimal-2:9.2.100-1.fc45.x86_64 (updates)\n"
                "Dec 24 09:00:04 rpm[618]: scriptlet %prein(vim-minimal-2:9.2.100-1.fc45.x86_64) failure: 2\n"
                "Dec 24 09:00:04 rpm[618]: install vim-minimal-2:9.2.100-1.fc45.x86_64: failure\n"
                "Dec 24 09:00:07 pk-offline-update[612]: writing failed results"_s;
    return facts;
}

/// A new version of the system.
QList<PendingUpdate> upgradeChanges()
{
    return {
        {u"fedora-release-kde"_s, u"46-1"_s, u"noarch"_s, u"fedora"_s, u"Upgrade"_s, {}, {}},
        {u"firefox"_s, u"0:152.0-1.fc46"_s, u"x86_64"_s, u"fedora"_s, u"Upgrade"_s, {}, {}},
        {u"kernel-core"_s, u"0:7.4.2-300.fc46"_s, u"x86_64"_s, u"fedora"_s, u"Install"_s, {}, {}},
        {u"old-codec-library"_s, u"1.2-3.fc45"_s, u"x86_64"_s, u"installed"_s, u"Remove"_s, {}, {}},
        {u"plasma-workspace"_s, u"0:6.8.1-1.fc46"_s, u"x86_64"_s, u"fedora"_s, u"Upgrade"_s, {}, {}},
    };
}

/// Nothing that the Smart mode would hold back.
QList<PendingUpdate> programUpdates()
{
    return {systemUpdates().first(), systemUpdates().last()};
}
}

Demo::Demo()
    : m_backend(500)
{
    m_backend.available = systemUpdates();
    m_backend.upgrade = upgradeChanges();
    m_backend.enabledRepositories = QStringList{u"Copr repo for upsy owned by somebody"_s, u"Fedora 45 - x86_64"_s, u"Fedora 45 - x86_64 - Updates"_s, u"RPM Fusion for Fedora 45 - Free"_s};
}

ReleaseFinder::System Demo::system() const
{
    return {.name = u"Fedora Linux"_s, .version = u"45"_s, .homepage = u"https://fedoraproject.org/"_s, .metainfo = m_dir.filePath(u"system.metainfo.xml"_s)};
}

void Demo::setNewVersion(const QString &version)
{
    QFile file(system().metainfo);
    if (version.isEmpty()) {
        file.remove();
    } else if (file.open(QIODevice::WriteOnly)) {
        file.write(u"<component type=\"operating-system\"><id>org.fedoraproject.fedora</id><name>Fedora Linux</name><summary>Demo</summary>"
                   "<releases><release version=\"%1\" type=\"stable\"/></releases></component>"_s.arg(version).toUtf8());
    }
}

FakeBackend *Demo::backend()
{
    return &m_backend;
}

QString Demo::memoryFile() const
{
    return m_dir.filePath(u"state"_s);
}

RestartPolicy::Timing Demo::timing()
{
    return {.hour = 1000, .awayCountdown = 20'000, .deadlineCountdown = 45'000, .snooze = 15'000, .grace = 0, .tick = 1000};
}

int Demo::awayAfter()
{
    return 10'000;
}

UpdateOptions Demo::adjusted(UpdateOptions options) const
{
    if (m_insistence) {
        options.insistence = *m_insistence;
        options.installMode = UpdateOptions::OnRestart;
        options.autoDownload = true;
        options.activeFromHour = options.activeToHour = 0;
        options.deadlineDays = 1;
        options.snoozes = std::max(1, options.snoozes);
    }
    return options;
}

QList<UpdateService::DemoAction> Demo::actions(UpdateController *controller, UpdateMemory *memory)
{
    struct Scene {
        QList<PendingUpdate> updates;
        QStringList programs = {};
        bool failed = false; // while installing during a restart
        std::optional<UpdateOptions::Insistence> insistence = {};
        QString newVersion = {}; // of the system
    };
    // Starts over, whatever the demo was showing.
    auto show = [this, controller, memory](const Scene &scene) {
        return [this, controller, memory, scene] {
            if (controller->busy()) {
                return;
            }
            m_backend.available = scene.updates;
            m_backend.offline = {};
            m_backend.outdated = scene.programs;
            memory->clear();
            if (scene.failed) {
                m_backend.offline.lastInstall = OfflineStatus::Failed;
                m_backend.offline.lastError = u"Transaction failed"_s;
                m_backend.facts = failure();
                memory->setScheduledInBoot(u"the one before"_s);
                memory->setStagedUpdates(scene.updates);
            }
            setNewVersion(scene.newVersion);
            controller->setSystemVersion(u"45"_s);
            m_insistence = scene.insistence;
            controller->start();
            Q_EMIT optionsChanged();
        };
    };
    return {
        {i18nc("@action:inmenu", "Demo: Find program updates"), show({.updates = programUpdates()})},
        {i18nc("@action:inmenu", "Demo: Find updates that need programs restarted"), show({.updates = programUpdates(), .programs = {u"org.mozilla.firefox"_s}})},
        {i18nc("@action:inmenu", "Demo: Find updates that need a new login"), show({.updates = sessionUpdates()})},
        {i18nc("@action:inmenu", "Demo: Find system updates"), show({.updates = systemUpdates()})},
        {i18nc("@action:inmenu", "Demo: Find nothing"), show({})},
        {i18nc("@action:inmenu", "Demo: Find a new version of the system"), show({.updates = {}, .newVersion = u"46"_s})},
        {i18nc("@action:inmenu", "Demo: Fail"), show({.updates = systemUpdates(), .failed = true})},
        {i18nc("@action:inmenu", "Demo: Quiet"), show({.updates = systemUpdates(), .insistence = UpdateOptions::Quiet})},
        {i18nc("@action:inmenu", "Demo: Remind me"), show({.updates = systemUpdates(), .insistence = UpdateOptions::Remind})},
        {i18nc("@action:inmenu", "Demo: Restart while I am away for 10 seconds"), show({.updates = systemUpdates(), .insistence = UpdateOptions::WhenAway})},
        {i18nc("@action:inmenu", "Demo: Restart after a deadline"), show({.updates = systemUpdates(), .insistence = UpdateOptions::Deadline})},
    };
}

void Demo::pretendRestart(UpdateController *controller, UpdateMemory *memory)
{
    if (m_backend.offline.scheduled) {
        m_backend.available.clear();
        m_backend.offline = {};
        memory->setScheduledInBoot(u"the one before"_s);
    }
    if (m_backend.offline.upgradeScheduled) {
        m_backend.offline = {};
        memory->setUpgrade(u"the one before"_s, u"46"_s);
        controller->setSystemVersion(u"46"_s);
        memory->setNextRelease({});
        setNewVersion({});
        Q_EMIT optionsChanged();
    }
    memory->setRestartNeededInBoot({});
    memory->setLogOutNeededInSession({});
    controller->start();
}
