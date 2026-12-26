// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "fakebackend.h"
#include "releasefinder.h"
#include "restartpolicy.h"
#include "updateservice.h"

#include <QTemporaryDir>

#include <optional>

/// Everything that `upsy --demo` does differently: a pretend package manager,
/// a clock on which an hour lasts a second, and actions to try each situation.
class Demo : public QObject
{
    Q_OBJECT
public:
    Demo();

    FakeBackend *backend();
    QString memoryFile() const;
    ReleaseFinder::System system() const;
    static RestartPolicy::Timing timing();
    /// The user's options, or what the last action wants to show.
    UpdateOptions adjusted(UpdateOptions options) const;
    /// How long the user must be away to count as such.
    static int awayAfter();

    /// Neither argument is owned.
    QList<UpdateService::DemoAction> actions(UpdateController *controller, UpdateMemory *memory);
    /// What the next login would find.
    void pretendRestart(UpdateController *controller, UpdateMemory *memory);

Q_SIGNALS:
    void optionsChanged();

private:
    void setNewVersion(const QString &version);

    QTemporaryDir m_dir;
    FakeBackend m_backend;
    std::optional<UpdateOptions::Insistence> m_insistence;
};
