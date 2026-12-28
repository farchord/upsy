// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatecontroller.h"

class RestartPolicy;

/// Turns the controller's state into words, shared by the widget and the notifications.
class StatePresenter : public QObject
{
    Q_OBJECT
public:
    StatePresenter(const UpdateController *controller, const RestartPolicy *policy, QObject *parent = nullptr);

    QString title() const;
    QString details() const;

Q_SIGNALS:
    void changed();

private:
    QString countNote() const;
    QString securityNote() const;
    QString upgradeName() const;
    QString automaticNote() const;
    QString earlierNote() const;
    QString waitingNote() const;

    const UpdateController *const m_controller;
    const RestartPolicy *const m_policy;
};
