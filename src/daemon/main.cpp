// SPDX-License-Identifier: GPL-2.0-or-later
#include "coretranslator.h"
#include "demo.h"
#include "notifier.h"
#include "packagekitbackend.h"
#include "releasefinder.h"
#include "sessionrestarter.h"
#include "statepresenter.h"
#include "systemabilities.h"
#include "systemguard.h"
#include "updateservice.h"

#include <KAboutData>
#include <KConfigWatcher>
#include <KLocalizedString>

#include <QCommandLineParser>
#include <QFile>
#include <QGuiApplication>
#include <QTimer>

#include <updatersettings.h>

#include <chrono>
#include <memory>

#include <unistd.h>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
UpdateOptions options(const UpdaterSettings &settings)
{
    UpdateOptions options;
    switch (settings.installMode()) {
    case UpdaterSettings::OnRestart:
        options.installMode = UpdateOptions::OnRestart;
        break;
    case UpdaterSettings::Smart:
        options.installMode = UpdateOptions::Smart;
        break;
    case UpdaterSettings::RightAway:
        options.installMode = UpdateOptions::RightAway;
        break;
    }
    switch (settings.insistence()) {
    case UpdaterSettings::Quiet:
        options.insistence = UpdateOptions::Quiet;
        break;
    case UpdaterSettings::Remind:
        options.insistence = UpdateOptions::Remind;
        break;
    case UpdaterSettings::WhenAway:
        options.insistence = UpdateOptions::WhenAway;
        break;
    case UpdaterSettings::Deadline:
        options.insistence = UpdateOptions::Deadline;
        break;
    }
    options.restartPackages = settings.restartPackages();
    options.checkIntervalHours = settings.checkIntervalHours();
    options.dailySecurityChecks = settings.dailySecurityChecks();
    options.autoDownload = settings.autoDownload();
    options.awayMinutes = settings.awayMinutes();
    options.activeFromHour = settings.activeFromHour();
    options.activeToHour = settings.activeToHour();
    options.deadlineDays = settings.deadlineDays();
    options.snoozes = settings.snoozes();
    return options;
}

/// Whether an update has put another file in the place of this program.
bool isReplaced()
{
    return QFile::symLinkTarget(u"/proc/self/exe"_s).endsWith(" (deleted)"_L1) && QFile::exists(QCoreApplication::applicationFilePath());
}

int run(int argc, char **argv, QString *startNext)
{
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QCoreApplication::setQuitLockEnabled(false);
    KLocalizedString::setApplicationDomain("upsy");
    CoreTranslator coreTranslator;
    QCoreApplication::installTranslator(&coreTranslator);

    KAboutData about(u"upsy"_s, QStringLiteral(UPDATER_NAME), QString::fromLatin1(UPDATER_VERSION));
    about.setShortDescription(i18n("Finds, downloads and installs system updates in the background"));
    about.setDesktopFileName(u"org.upsy"_s);
    KAboutData::setApplicationData(about);

    QCommandLineParser parser;
    about.setupCommandLine(&parser);
    const QCommandLineOption demoOption(u"demo"_s, i18n("Pretend to update, without touching the system"));
    parser.addOption(demoOption);
    parser.process(app);
    about.processCommandLine(&parser);
    const bool demo = parser.isSet(demoOption);

    // The demo follows the real settings but forgets everything it does.
    const auto pretend = demo ? std::make_unique<Demo>() : nullptr;
    UpdateMemory memory(demo ? pretend->memoryFile() : QString());
    UpdaterSettings settings;
    std::unique_ptr<PackageKitBackend> packageKit;
    if (!demo) {
        packageKit = std::make_unique<PackageKitBackend>();
    }
    UpdateController controller(demo ? static_cast<UpdateBackend *>(pretend->backend()) : packageKit.get(), &memory);
    AbilitiesReader system;
    SystemGuard guard(demo);
    RestartPolicy policy(&controller, &memory, &guard, demo ? Demo::timing() : RestartPolicy::Timing());
    auto applyOptions = [&] {
        const UpdateOptions chosen = demo ? pretend->adjusted(options(settings)) : system.abilities().limited(options(settings));
        guard.setAwayAfter(demo ? Demo::awayAfter() : chosen.awayMinutes * 60 * 1000);
        controller.setOptions(chosen);
        policy.setOptions(chosen);
    };
    applyOptions();
    // The address is only for releases of the distribution, so the demo does without.
    ReleaseFinder finder(demo ? pretend->system() : ReleaseFinder::System::current(), demo ? QUrl() : QUrl(QStringLiteral(UPDATER_RELEASES_URL)), &memory);
    const auto watcher = KConfigWatcher::create(settings.sharedConfig());
    QObject::connect(watcher.data(), &KConfigWatcher::configChanged, &app, [&] {
        settings.load();
        applyOptions();
        finder.setEnabled(settings.announceReleases());
    });

    StatePresenter presenter(&controller, &policy);
    Notifier notifier(&controller, &policy, &presenter);
    SessionRestarter restarter;
    QObject::connect(&restarter, &SessionRestarter::failed, &app, [](const QString &message) {
        qWarning("Could not restart: %s", qUtf8Printable(message));
    });
    UpdateService service(&controller, &policy, &presenter, [&](bool unattended) {
        if (demo) {
            notifier.pretendRestart();
            QTimer::singleShot(0, &app, [&] {
                pretend->pretendRestart(&controller, &memory);
            });
#ifdef UPDATER_SINGLE_RESTART
        } else if (controller.scheduled() && settings.singleRestart() && system.abilities().singleRestart) {
            restarter.restartOnce();
#endif
        } else if (unattended) {
            restarter.restart();
        } else {
            restarter.promptRestart();
        }
    });
    service.setLogOutFunction([&] {
        if (demo) {
            notifier.pretendLogOut();
            controller.dismissAppsNeedRestart();
        } else {
            restarter.promptLogOut();
        }
    });
    service.setReleaseFinder(&finder);
    QObject::connect(&finder, &ReleaseFinder::changed, &notifier, [&] {
        notifier.announceRelease(finder, &memory);
    });
    if (demo) {
        service.setDemoActions(pretend->actions(&controller, &memory));
        QObject::connect(pretend.get(), &Demo::optionsChanged, &app, [&] {
            applyOptions();
            // Forget what the last scene has found.
            finder.setEnabled(false);
            finder.setEnabled(settings.announceReleases());
        });
    }

    // A demo runs next to the real thing, and the widget shows the demo meanwhile.
    const QString name = demo ? UpdateService::demoName() : UpdateService::name();
    if (!service.registerOnBus(name)) {
        UpdateService::requestShow(name);
        return 0;
    }
    QObject::connect(&notifier, &Notifier::showRequested, &service, &UpdateService::ShowRequested);
    QObject::connect(&notifier, &Notifier::proceedRequested, &service, [&service] {
        service.proceed(false);
    });

    // After an update of this program, continue as the new version. Two looks in
    // a row, to give the package manager time to finish.
    QTimer replacedTimer;
    bool replacedBefore = false;
    QObject::connect(&replacedTimer, &QTimer::timeout, &app, [&] {
        const bool replaced = isReplaced() && !controller.busy() && !policy.countdownEnd().isValid();
        if (replaced && replacedBefore && !SystemGuard::packagesAreChanging()) {
            *startNext = QCoreApplication::applicationFilePath();
            QCoreApplication::quit();
        }
        replacedBefore = replaced;
    });
    if (!demo) {
        replacedTimer.start(30s);
    }

    finder.setEnabled(settings.announceReleases());
    if (demo) {
        SystemAbilities everything;
        everything.systemUpgrade = true;
        controller.setAbilities(everything);
        controller.start();
    } else {
        QObject::connect(&system, &AbilitiesReader::finished, &app, [&](const SystemAbilities &abilities) {
            packageKit->setAbilities(abilities);
            controller.setAbilities(abilities);
            applyOptions();
            controller.start();
        });
        system.read();
    }
    return app.exec();
}
}

int main(int argc, char **argv)
{
    QString startNext;
    const int result = run(argc, argv, &startNext);
    if (!startNext.isEmpty()) {
        execv(startNext.toLocal8Bit().constData(), argv);
    }
    return result;
}
