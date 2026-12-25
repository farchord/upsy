// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QColor>
#include <QHash>
#include <QIcon>

/// The tray icons: the logo with a badge for the state.
/// Which logo and badges is decided by the UPDATER_* options in CMake.
class StateIcons
{
public:
    /// `state` as UpdateService names it, such as "UpToDate". Empty: only the logo.
    QIcon icon(const QString &state, const QColor &textColor);

private:
    static QIcon compose(const QString &name, const QColor &textColor);
    static QIcon load(const QString &nameOrFile);
    static QPixmap logo(int size, const QColor &textColor);

    QHash<std::pair<QString, QRgb>, QIcon> m_cache;
};
