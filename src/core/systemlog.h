// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QStringList>

#include <functional>

/// Reads systemd's journal, as far as the user may.
namespace SystemLog
{
/// Calls `done` with what the arguments select, or with nothing. `context` may be deleted meanwhile.
void read(const QStringList &arguments, QObject *context, std::function<void(const QString &text)> done);

/// Leaves out what only shows progress, and all but the end of long texts.
QString condense(const QString &text, int maxLines);
}
