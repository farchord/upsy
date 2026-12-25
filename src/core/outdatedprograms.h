// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QStringList>

/// Finds programs of this user that still run code which an update has replaced.
/// Advisories hardly ever say that a program needs to be restarted.
namespace OutdatedPrograms
{
/// The desktop file names, such as "org.kde.dolphin", of programs that the user
/// has opened. Services and programs without a window of their own are left out,
/// because the user could do nothing about them. `proc` is only different in tests.
QStringList find(const QString &proc = QStringLiteral("/proc"));
}
